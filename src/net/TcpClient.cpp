#include "backage/net/TcpClient.hpp"

#include "TcpClientImpl.hpp"

#include <asio.hpp>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <string>
#include <utility>

#if !defined(_WIN32)
#include <sys/socket.h>
#include <sys/time.h>
#endif

namespace backage::net {

TcpClient::TcpClient()
    : impl_(std::make_unique<detail::TcpClientImpl>()) {}

TcpClient::TcpClient(std::unique_ptr<detail::TcpClientImpl> impl)
    : impl_(std::move(impl)) {}

TcpClient::~TcpClient() = default;

TcpClient::TcpClient(TcpClient&&) noexcept = default;

TcpClient& TcpClient::operator=(TcpClient&&) noexcept = default;

std::expected<void, std::error_code>
TcpClient::Connect(std::string_view host, std::uint16_t port,
                   std::chrono::milliseconds timeout) {
    if (!impl_) {
        return std::unexpected(
            std::make_error_code(std::errc::not_connected));
    }

    Close();

    asio::error_code error;
    asio::ip::tcp::resolver resolver(*impl_->io);
    const auto endpoints = resolver.resolve(std::string(host),
                                            std::to_string(port), error);
    if (error) {
        return std::unexpected(error);
    }

    bool finished = false;
    bool timed_out = false;
    asio::error_code connect_error;
    asio::steady_timer timer(*impl_->io);
    timer.expires_after(timeout);
    timer.async_wait([this, &timed_out](const asio::error_code& timer_error) {
        if (!timer_error) {
            timed_out = true;
            asio::error_code ignored;
            impl_->socket.close(ignored);
        }
    });

    asio::async_connect(
        impl_->socket, endpoints,
        [this, &finished, &connect_error, &timer](
            const asio::error_code& operation_error,
            const asio::ip::tcp::endpoint&) {
            connect_error = operation_error;
            finished = true;
            timer.cancel();
        });

    impl_->io->restart();
    impl_->io->run();

    if (timed_out) {
        return std::unexpected(
            std::make_error_code(std::errc::timed_out));
    }
    if (!finished) {
        return std::unexpected(
            std::make_error_code(std::errc::operation_canceled));
    }
    if (connect_error) {
        impl_->socket.close(error);
        return std::unexpected(connect_error);
    }
    if (!impl_->socket.is_open()) {
        return std::unexpected(
            std::make_error_code(std::errc::not_connected));
    }

    impl_->socket.set_option(asio::ip::tcp::no_delay(true), error);
    impl_->AcquireBuffer();
    return {};
}

std::expected<void, std::error_code>
TcpClient::SetTimeout(std::chrono::milliseconds timeout) {
    if (!impl_ || !impl_->socket.is_open()) {
        return std::unexpected(
            std::make_error_code(std::errc::not_connected));
    }

    const auto native = impl_->socket.native_handle();
#if defined(_WIN32)
    const DWORD milliseconds =
        timeout.count() <= 0
            ? 0
            : static_cast<DWORD>(std::min<long long>(
                  timeout.count(), 0x7FFFFFFFLL));
    if (::setsockopt(native, SOL_SOCKET, SO_RCVTIMEO,
                     reinterpret_cast<const char*>(&milliseconds),
                     sizeof(milliseconds)) == SOCKET_ERROR ||
        ::setsockopt(native, SOL_SOCKET, SO_SNDTIMEO,
                     reinterpret_cast<const char*>(&milliseconds),
                     sizeof(milliseconds)) == SOCKET_ERROR) {
        return std::unexpected(
            std::error_code(WSAGetLastError(), std::system_category()));
    }
#else
    const auto seconds =
        std::chrono::duration_cast<std::chrono::seconds>(timeout);
    timeval value{};
    value.tv_sec = static_cast<time_t>(seconds.count());
    value.tv_usec = static_cast<suseconds_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            timeout - seconds)
            .count());
    if (::setsockopt(native, SOL_SOCKET, SO_RCVTIMEO, &value,
                     sizeof(value)) != 0 ||
        ::setsockopt(native, SOL_SOCKET, SO_SNDTIMEO, &value,
                     sizeof(value)) != 0) {
        return std::unexpected(
            std::error_code(errno, std::system_category()));
    }
#endif
    return {};
}

void TcpClient::Close() noexcept {
    if (!impl_) {
        return;
    }

    if (impl_->socket.is_open()) {
        asio::error_code error;
        impl_->socket.shutdown(asio::ip::tcp::socket::shutdown_both, error);
        impl_->socket.close(error);
    }
    impl_->ReleaseBuffer();
}

bool TcpClient::IsOpen() const noexcept {
    return impl_ && impl_->socket.is_open();
}

std::expected<std::size_t, std::error_code>
TcpClient::Send(std::span<const std::byte> data) {
    if (!IsOpen()) {
        return std::unexpected(
            std::make_error_code(std::errc::not_connected));
    }
    if (data.empty()) {
        return 0;
    }

    asio::error_code error;
    const auto sent =
        asio::write(impl_->socket, asio::buffer(data.data(), data.size()), error);
    if (error) {
        return std::unexpected(error);
    }
    return sent;
}

std::expected<std::vector<std::byte>, std::error_code>
TcpClient::Receive(std::size_t max_bytes) {
    if (!IsOpen()) {
        return std::unexpected(
            std::make_error_code(std::errc::not_connected));
    }
    if (max_bytes == 0) {
        return std::vector<std::byte>{};
    }

    const std::size_t read_size =
        std::min(max_bytes, impl_->receive_buffer.size());
    asio::error_code error;
    const auto received =
        impl_->socket.read_some(
            asio::buffer(impl_->receive_buffer.data(), read_size), error);
    if (error) {
        if (error == asio::error::eof ||
            error == asio::error::connection_reset) {
            Close();
            return std::vector<std::byte>{};
        }
        return std::unexpected(error);
    }

    return std::vector<std::byte>(impl_->receive_buffer.begin(),
                                  impl_->receive_buffer.begin() + received);
}

std::string TcpClient::RemoteAddress() const {
    if (!impl_ || !impl_->socket.is_open()) {
        return {};
    }

    asio::error_code error;
    const auto endpoint = impl_->socket.remote_endpoint(error);
    if (error) {
        return {};
    }

    return endpoint.address().to_string() + ":" +
           std::to_string(endpoint.port());
}

}  // namespace backage::net
