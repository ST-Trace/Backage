#include "backage/net/UdpSocket.hpp"

#include <asio.hpp>

#include <string>
#include <utility>

namespace backage::net {

struct UdpSocket::Impl {
    Impl()
        : io(std::make_shared<asio::io_context>()), socket(*io) {}

    std::shared_ptr<asio::io_context> io;
    asio::ip::udp::socket socket;
};

UdpSocket::UdpSocket() : impl_(std::make_unique<Impl>()) {}

UdpSocket::~UdpSocket() = default;

UdpSocket::UdpSocket(UdpSocket&&) noexcept = default;

UdpSocket& UdpSocket::operator=(UdpSocket&&) noexcept = default;

std::expected<void, std::error_code>
UdpSocket::Bind(std::string_view bind_address, std::uint16_t port) {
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

    if (impl_->socket.is_open()) {
        impl_->socket.close(error);
    }

    const asio::ip::udp::endpoint endpoint(address, port);
    impl_->socket.open(endpoint.protocol(), error);
    if (error) {
        return std::unexpected(error);
    }

    impl_->socket.bind(endpoint, error);
    if (error) {
        impl_->socket.close(error);
        return std::unexpected(error);
    }

    return {};
}

std::expected<std::size_t, std::error_code>
UdpSocket::SendTo(std::span<const std::byte> data, std::string_view host,
                  std::uint16_t port) {
    if (!IsOpen()) {
        return std::unexpected(
            std::make_error_code(std::errc::not_connected));
    }
    if (data.empty()) {
        return 0;
    }

    asio::error_code error;
    asio::ip::udp::resolver resolver(*impl_->io);
    const auto endpoints = resolver.resolve(std::string(host),
                                            std::to_string(port), error);
    if (error || endpoints.empty()) {
        return std::unexpected(error ? error
                                     : std::make_error_code(std::errc::invalid_argument));
    }

    const auto sent = impl_->socket.send_to(
        asio::buffer(data.data(), data.size()), *endpoints.begin(), 0, error);
    if (error) {
        return std::unexpected(error);
    }
    return sent;
}

std::expected<std::vector<std::byte>, std::error_code>
UdpSocket::ReceiveFrom(std::size_t max_bytes, std::string& remote_address) {
    if (!IsOpen()) {
        return std::unexpected(
            std::make_error_code(std::errc::not_connected));
    }
    if (max_bytes == 0) {
        return std::vector<std::byte>{};
    }

    std::vector<std::byte> bytes(max_bytes);
    asio::ip::udp::endpoint remote;
    asio::error_code error;
    const auto received = impl_->socket.receive_from(
        asio::buffer(bytes), remote, 0, error);
    if (error) {
        return std::unexpected(error);
    }

    remote_address = remote.address().to_string() + ":" +
                     std::to_string(remote.port());
    bytes.resize(received);
    return bytes;
}

void UdpSocket::Close() noexcept {
    if (!impl_ || !impl_->socket.is_open()) {
        return;
    }

    asio::error_code error;
    impl_->socket.close(error);
}

bool UdpSocket::IsOpen() const noexcept {
    return impl_ && impl_->socket.is_open();
}

}  // namespace backage::net
