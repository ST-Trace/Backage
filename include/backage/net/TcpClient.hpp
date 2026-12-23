#pragma once

#include <cstddef>
#include <cstdint>
#include <chrono>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace backage::net {

// One fixed receive buffer per TCP connection.  It is acquired only after a
// successful connect/accept and released by Close().
inline constexpr std::size_t kConnectionBufferSize{64U * 1024U};

namespace detail {
struct TcpClientImpl;
}

class TcpListener;

class TcpClient {
public:
    TcpClient();
    ~TcpClient();

    TcpClient(TcpClient&&) noexcept;
    TcpClient& operator=(TcpClient&&) noexcept;
    TcpClient(const TcpClient&) = delete;
    TcpClient& operator=(const TcpClient&) = delete;

    [[nodiscard]] std::expected<void, std::error_code>
    Connect(std::string_view host, std::uint16_t port,
            std::chrono::milliseconds timeout = std::chrono::seconds(10));

    [[nodiscard]] std::expected<void, std::error_code>
    SetTimeout(std::chrono::milliseconds timeout);

    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept;

    [[nodiscard]] std::expected<std::size_t, std::error_code>
    Send(std::span<const std::byte> data);

    // Reads at most kConnectionBufferSize bytes in one call.  A frame reader
    // must accumulate bytes until a complete BackageHeader + payload exists.
    [[nodiscard]] std::expected<std::vector<std::byte>, std::error_code>
    Receive(std::size_t max_bytes);

    [[nodiscard]] std::string RemoteAddress() const;

private:
    explicit TcpClient(std::unique_ptr<detail::TcpClientImpl> impl);

    std::unique_ptr<detail::TcpClientImpl> impl_;

    friend class TcpListener;
};

}  // namespace backage::net
