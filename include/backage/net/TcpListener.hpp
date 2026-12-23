#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <string_view>
#include <system_error>

#include "backage/net/TcpClient.hpp"

namespace backage::net {

class TcpListener {
public:
    TcpListener();
    ~TcpListener();

    TcpListener(TcpListener&&) noexcept;
    TcpListener& operator=(TcpListener&&) noexcept;
    TcpListener(const TcpListener&) = delete;
    TcpListener& operator=(const TcpListener&) = delete;

    [[nodiscard]] std::expected<void, std::error_code>
    Listen(std::string_view bind_address, std::uint16_t port,
           bool ipv6_only = false);

    [[nodiscard]] std::expected<void, std::error_code>
    SetNonBlocking(bool enabled);

    [[nodiscard]] std::expected<TcpClient, std::error_code> Accept();

    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept;
    [[nodiscard]] std::uint16_t LocalPort() const noexcept;

private:
    struct Impl;

    std::unique_ptr<Impl> impl_;
};

}  // namespace backage::net
