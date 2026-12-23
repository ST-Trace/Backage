#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

#include <asio.hpp>
#include <asio/awaitable.hpp>

namespace backage::net {

class AsyncTcpClient {
public:
    explicit AsyncTcpClient(asio::io_context& io);

    AsyncTcpClient(AsyncTcpClient&&) noexcept = default;
    AsyncTcpClient& operator=(AsyncTcpClient&&) noexcept = default;
    AsyncTcpClient(const AsyncTcpClient&) = delete;
    AsyncTcpClient& operator=(const AsyncTcpClient&) = delete;

    [[nodiscard]] asio::awaitable<void> Connect(std::string host,
                                                std::string port);
    [[nodiscard]] asio::awaitable<void> Send(std::span<const std::byte> data);
    [[nodiscard]] asio::awaitable<std::vector<std::byte>>
    Receive(std::size_t max_bytes);

    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept;
    [[nodiscard]] std::string RemoteEndpoint() const;

private:
    friend class AsyncTcpListener;

    explicit AsyncTcpClient(asio::ip::tcp::socket socket);

    asio::ip::tcp::socket socket_;
};

}  // namespace backage::net
