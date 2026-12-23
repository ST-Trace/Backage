#include "backage/server/Server.hpp"

#include <asio.hpp>
#include <asio/awaitable.hpp>
#include <asio/co_spawn.hpp>
#include <asio/detached.hpp>
#include <asio/use_awaitable.hpp>

#include <atomic>
#include <exception>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "backage/Log.hpp"
#include "backage/Version.hpp"
#include "backage/net/AsyncTcpClient.hpp"
#include "backage/net/AsyncTcpListener.hpp"
#include "backage/protocol/Message.hpp"

namespace backage::server {
namespace {

asio::awaitable<void>
HandleClient(net::AsyncTcpClient client,
             std::shared_ptr<const std::vector<std::byte>> welcome,
             std::string remote) {
    try {
        co_await client.Send(*welcome);
        backage::log(
            LogLevel::info,
            std::format(
                "operation=tcp.send message_id={} message_type={} bytes={} "
                "peer={}",
                static_cast<std::uint32_t>(protocol::BackgeType::STC_WELCOME),
                protocol::ToString(protocol::BackgeType::STC_WELCOME),
                welcome->size(), remote));
    } catch (const std::exception& exception) {
        backage::log(
            LogLevel::error,
            std::format("operation=tcp.send result=failed peer={} error={}",
                        remote, exception.what()));
    }

    client.Close();
}

asio::awaitable<void>
AcceptLoop(std::shared_ptr<net::AsyncTcpListener> listener,
           asio::io_context& io, std::string bind_address,
           std::uint16_t port,
           std::shared_ptr<const std::vector<std::byte>> welcome,
           std::atomic<bool>& failed) {
    try {
        const std::string endpoint_text =
            std::format("{}:{}", bind_address, port);
        co_await listener->Listen(bind_address, port);
        backage::log(
            LogLevel::info,
            std::format("operation=tcp.listen endpoint={}",
                        endpoint_text));

        while (true) {
            auto client = co_await listener->Accept();
            std::string remote = client.RemoteEndpoint();
            backage::log(
                LogLevel::info,
                std::format("operation=tcp.accept peer={}", remote));

            asio::co_spawn(
                io,
                HandleClient(std::move(client), welcome, std::move(remote)),
                asio::detached);
        }
    } catch (const std::exception& exception) {
        failed.store(true, std::memory_order_release);
        backage::log(
            LogLevel::error,
            std::format("operation=tcp.listen result=failed error={}",
                        exception.what()));
    }
}

}  // namespace

Server::Server(ServerConfig config) : config_(std::move(config)) {}

const ServerConfig& Server::Config() const noexcept {
    return config_;
}

std::string Server::Endpoint() const {
    return std::format("{}:{}", config_.bind_address, config_.port);
}

int Server::Run() {
    const auto welcome = protocol::Encode(
        protocol::BackageMessage{
            protocol::BackageHeader{
                protocol::kServerMagic,
                static_cast<std::uint32_t>(protocol::BackgeType::STC_WELCOME),
                0},
            {},
        });
    if (!welcome) {
        log(LogLevel::error,
            std::format("operation=protocol.encode message_id={} "
                        "message_type={} result=failed error={}",
                        static_cast<std::uint32_t>(
                            protocol::BackgeType::STC_WELCOME),
                        protocol::ToString(protocol::BackgeType::STC_WELCOME),
                        protocol::ToString(welcome.error())));
        return 1;
    }

    auto welcome_frame =
        std::make_shared<const std::vector<std::byte>>(*welcome);
    asio::io_context io;
    auto listener = std::make_shared<net::AsyncTcpListener>(io);
    std::atomic<bool> failed{false};

    asio::co_spawn(
        io,
        AcceptLoop(listener, io, config_.bind_address, config_.port,
                   welcome_frame, failed),
        asio::detached);
    io.run();

    return failed.load(std::memory_order_acquire) ? 1 : 0;
}

}  // namespace backage::server
