#include "backage/net/TcpListener.hpp"

#include "TcpClientImpl.hpp"

#include <asio.hpp>

#include <string>
#include <utility>

namespace backage::net {

struct TcpListener::Impl {
    Impl()
        : io(std::make_shared<asio::io_context>()), acceptor(*io) {}

    std::shared_ptr<asio::io_context> io;
    asio::ip::tcp::acceptor acceptor;
};

TcpListener::TcpListener() : impl_(std::make_unique<Impl>()) {}

TcpListener::~TcpListener() = default;

TcpListener::TcpListener(TcpListener&&) noexcept = default;

TcpListener& TcpListener::operator=(TcpListener&&) noexcept = default;

std::expected<void, std::error_code>
TcpListener::Listen(std::string_view bind_address, std::uint16_t port,
                    bool ipv6_only) {
    if (!impl_) {
        return std::unexpected(
            std::make_error_code(std::errc::not_connected));
    }

    asio::error_code error;
    const auto address =
        asio::ip::make_address(std::string(bind_address), error);
    if (error) {
        return std::unexpected(error);
    }

    if (impl_->acceptor.is_open()) {
        impl_->acceptor.close(error);
    }

    const asio::ip::tcp::endpoint endpoint(address, port);
    impl_->acceptor.open(endpoint.protocol(), error);
    if (error) {
        return std::unexpected(error);
    }

    if (address.is_v6()) {
        impl_->acceptor.set_option(asio::ip::v6_only(ipv6_only), error);
        if (error) {
            impl_->acceptor.close(error);
            return std::unexpected(error);
        }
    }

    impl_->acceptor.set_option(
        asio::ip::tcp::acceptor::reuse_address(true), error);
    if (error) {
        impl_->acceptor.close(error);
        return std::unexpected(error);
    }

    impl_->acceptor.bind(endpoint, error);
    if (error) {
        impl_->acceptor.close(error);
        return std::unexpected(error);
    }

    impl_->acceptor.listen(asio::socket_base::max_listen_connections, error);
    if (error) {
        impl_->acceptor.close(error);
        return std::unexpected(error);
    }

    return {};
}

std::expected<void, std::error_code>
TcpListener::SetNonBlocking(bool enabled) {
    if (!impl_ || !impl_->acceptor.is_open()) {
        return std::unexpected(
            std::make_error_code(std::errc::not_connected));
    }
    asio::error_code error;
    impl_->acceptor.non_blocking(enabled, error);
    if (error) {
        return std::unexpected(error);
    }
    return {};
}

std::expected<TcpClient, std::error_code> TcpListener::Accept() {
    if (!impl_ || !impl_->acceptor.is_open()) {
        return std::unexpected(
            std::make_error_code(std::errc::not_connected));
    }

    asio::ip::tcp::socket socket(*impl_->io);
    asio::error_code error;
    impl_->acceptor.accept(socket, error);
    if (error) {
        return std::unexpected(error);
    }

    auto impl =
        std::make_unique<detail::TcpClientImpl>(impl_->io, std::move(socket));
    return TcpClient(std::move(impl));
}

void TcpListener::Close() noexcept {
    if (!impl_ || !impl_->acceptor.is_open()) {
        return;
    }

    asio::error_code error;
    impl_->acceptor.close(error);
}

bool TcpListener::IsOpen() const noexcept {
    return impl_ && impl_->acceptor.is_open();
}

std::uint16_t TcpListener::LocalPort() const noexcept {
    if (!impl_ || !impl_->acceptor.is_open()) {
        return 0;
    }

    asio::error_code error;
    const auto endpoint = impl_->acceptor.local_endpoint(error);
    return error ? 0 : endpoint.port();
}

}  // namespace backage::net
