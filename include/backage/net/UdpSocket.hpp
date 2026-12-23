#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace backage::net {

class UdpSocket {
public:
    UdpSocket();
    ~UdpSocket();

    UdpSocket(UdpSocket&&) noexcept;
    UdpSocket& operator=(UdpSocket&&) noexcept;
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    [[nodiscard]] std::expected<void, std::error_code>
    Bind(std::string_view bind_address, std::uint16_t port);

    [[nodiscard]] std::expected<std::size_t, std::error_code>
    SendTo(std::span<const std::byte> data, std::string_view host,
           std::uint16_t port);

    [[nodiscard]] std::expected<std::vector<std::byte>, std::error_code>
    ReceiveFrom(std::size_t max_bytes, std::string& remote_address);

    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept;

private:
    struct Impl;

    std::unique_ptr<Impl> impl_;
};

}  // namespace backage::net
