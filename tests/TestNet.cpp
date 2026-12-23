#include "backage/net/AsyncTcpClient.hpp"
#include "backage/net/AsyncTcpListener.hpp"
#include "backage/net/TcpClient.hpp"
#include "backage/net/TcpListener.hpp"
#include "backage/net/UdpSocket.hpp"

#include <asio.hpp>
#include <asio/co_spawn.hpp>
#include <asio/detached.hpp>
#include <asio/use_awaitable.hpp>

#include <array>
#include <iostream>
#include <string>
#include <string_view>

namespace {

int g_failures = 0;

void check(bool condition, std::string_view expression, int line) {
    if (!condition) {
        std::cerr << "FAILED (line " << line << "): " << expression << '\n';
        ++g_failures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

}  // namespace

int main() {
    using namespace backage::net;

    TcpClient client;
    CHECK(!client.IsOpen());
    client.Close();

    TcpListener listener;
    auto listening = listener.Listen("127.0.0.1", 0);
    CHECK(listening.has_value());
    CHECK(listener.IsOpen());
    CHECK(listener.LocalPort() != 0);
    listener.Close();
    CHECK(!listener.IsOpen());

    UdpSocket socket;
    auto bound = socket.Bind("127.0.0.1", 0);
    CHECK(bound.has_value());
    CHECK(socket.IsOpen());
    socket.Close();
    CHECK(!socket.IsOpen());

    asio::io_context io;
    AsyncTcpListener async_listener(io);
    bool server_ok = false;
    asio::co_spawn(
        io,
        [&]() -> asio::awaitable<void> {
            try {
                co_await async_listener.Listen("127.0.0.1", 0);
                auto accepted = co_await async_listener.Accept();
                const auto request = co_await accepted.Receive(32);
                co_await accepted.Send(request);
                accepted.Close();
                server_ok = true;
            } catch (...) {
                server_ok = false;
            }
        },
        asio::detached);

    io.run_one();
    CHECK(async_listener.LocalPort() != 0);

    AsyncTcpClient async_client(io);
    bool client_ok = false;
    asio::co_spawn(
        io,
        [&]() -> asio::awaitable<void> {
            try {
                co_await async_client.Connect(
                    "127.0.0.1",
                    std::to_string(async_listener.LocalPort()));
                const std::array<std::byte, 4> request{
                    std::byte{'B'}, std::byte{'a'}, std::byte{'k'},
                    std::byte{'C'}};
                co_await async_client.Send(request);
                const auto reply = co_await async_client.Receive(32);
                client_ok = reply.size() == request.size();
                async_client.Close();
            } catch (...) {
                client_ok = false;
            }
        },
        asio::detached);

    io.run();
    async_listener.Close();
    CHECK(server_ok);
    CHECK(client_ok);

    if (g_failures != 0) {
        std::cerr << g_failures << " network check(s) failed\n";
        return 1;
    }

    std::cout << "network tests passed\n";
    return 0;
}
