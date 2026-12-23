#pragma once

#include <cstdint>
#include <string>

#include <asio.hpp>
#include <asio/awaitable.hpp>

#include "backage/net/AsyncTcpClient.hpp"

namespace backage::net {

class AsyncTcpListener {
public:
    explicit AsyncTcpListener(asio::io_context& io);

    AsyncTcpListener(const AsyncTcpListener&) = delete;
    AsyncTcpListener& operator=(const AsyncTcpListener&) = delete;

    [[nodiscard]] asio::awaitable<void> Listen(std::string address,
                                               std::uint16_t port);
    [[nodiscard]] asio::awaitable<AsyncTcpClient> Accept();
    void Close() noexcept;
    [[nodiscard]] std::uint16_t LocalPort() const;

private:
    asio::ip::tcp::acceptor acceptor_;
};

}  // namespace backage::net
