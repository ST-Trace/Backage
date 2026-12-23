#include "backage/net/AsyncTcpListener.hpp"

#include <asio.hpp>
#include <asio/use_awaitable.hpp>

#include <utility>

namespace backage::net {

AsyncTcpListener::AsyncTcpListener(asio::io_context& io) : acceptor_(io) {}

asio::awaitable<void> AsyncTcpListener::Listen(std::string address,
                                               std::uint16_t port) {
    asio::error_code error;
    const auto bind_address = asio::ip::make_address(address, error);
    if (error) {
        throw asio::system_error(error, "invalid listen address");
    }

    const asio::ip::tcp::endpoint endpoint(bind_address, port);
    acceptor_.open(endpoint.protocol(), error);
    if (error) {
        throw asio::system_error(error, "acceptor open");
    }

    acceptor_.set_option(asio::ip::tcp::acceptor::reuse_address(true), error);
    if (error) {
        throw asio::system_error(error, "acceptor reuse_address");
    }

    acceptor_.bind(endpoint, error);
    if (error) {
        throw asio::system_error(error, "acceptor bind");
    }

    acceptor_.listen(asio::socket_base::max_listen_connections, error);
    if (error) {
        throw asio::system_error(error, "acceptor listen");
    }
    co_return;
}

asio::awaitable<AsyncTcpClient> AsyncTcpListener::Accept() {
    asio::ip::tcp::socket socket(co_await asio::this_coro::executor);
    co_await acceptor_.async_accept(socket, asio::use_awaitable);
    co_return AsyncTcpClient(std::move(socket));
}

void AsyncTcpListener::Close() noexcept {
    asio::error_code error;
    acceptor_.close(error);
}

std::uint16_t AsyncTcpListener::LocalPort() const {
    asio::error_code error;
    const auto endpoint = acceptor_.local_endpoint(error);
    return error ? 0 : endpoint.port();
}

}  // namespace backage::net
