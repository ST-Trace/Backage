#include "backage/net/AsyncTcpClient.hpp"

#include <asio.hpp>
#include <asio/use_awaitable.hpp>

#include <format>
#include <utility>

namespace backage::net {

AsyncTcpClient::AsyncTcpClient(asio::io_context& io) : socket_(io) {}

AsyncTcpClient::AsyncTcpClient(asio::ip::tcp::socket socket)
    : socket_(std::move(socket)) {}

asio::awaitable<void> AsyncTcpClient::Connect(std::string host,
                                              std::string port) {
    asio::ip::tcp::resolver resolver(socket_.get_executor());
    const auto endpoints = co_await resolver.async_resolve(
        host, port, asio::use_awaitable);
    co_await asio::async_connect(socket_, endpoints, asio::use_awaitable);
}

asio::awaitable<void> AsyncTcpClient::Send(
    std::span<const std::byte> data) {
    co_await asio::async_write(socket_, asio::buffer(data),
                               asio::use_awaitable);
}

asio::awaitable<std::vector<std::byte>> AsyncTcpClient::Receive(
    std::size_t max_bytes) {
    std::vector<std::byte> data(max_bytes);
    const auto received = co_await socket_.async_read_some(
        asio::buffer(data), asio::use_awaitable);
    data.resize(received);
    co_return data;
}

void AsyncTcpClient::Close() noexcept {
    asio::error_code error;
    socket_.close(error);
}

bool AsyncTcpClient::IsOpen() const noexcept {
    return socket_.is_open();
}

std::string AsyncTcpClient::RemoteEndpoint() const {
    asio::error_code error;
    const auto endpoint = socket_.remote_endpoint(error);
    if (error) {
        return "unknown";
    }
    return std::format("{}:{}", endpoint.address().to_string(),
                       endpoint.port());
}

}  // namespace backage::net
