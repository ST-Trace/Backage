#include "backage/discovery/LocalDiscovery.hpp"

#include <asio.hpp>
#include <asio/awaitable.hpp>
#include <asio/co_spawn.hpp>
#include <asio/detached.hpp>
#include <asio/redirect_error.hpp>
#include <asio/this_coro.hpp>
#include <asio/use_awaitable.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "DiscoveryPacket.hpp"
#include "backage/Log.hpp"

namespace backage::discovery {
namespace {

std::string_view KindName(detail::DiscoveryKind kind) noexcept {
    switch (kind) {
        case detail::DiscoveryKind::Announce:
            return "Announce";
        case detail::DiscoveryKind::Request:
            return "Request";
        case detail::DiscoveryKind::Response:
            return "Response";
        case detail::DiscoveryKind::AnonymousHandshake:
            return "AnonymousHandshake";
        case detail::DiscoveryKind::AnonymousHandshakeReply:
            return "AnonymousHandshakeReply";
        case detail::DiscoveryKind::RealNameHandshake:
            return "RealNameHandshake";
        case detail::DiscoveryKind::RealNameHandshakeReply:
            return "RealNameHandshakeReply";
    }
    return "Unknown";
}

std::string FormatKind(detail::DiscoveryKind kind) {
    return std::format("{} ({})", KindName(kind),
                       static_cast<std::uint32_t>(kind));
}

}  // namespace

struct LocalDiscovery::Impl {
    Impl() : receiver(io) {}

    ~Impl() {
        Stop();
    }

    std::expected<void, std::string>
    Start(const DiscoveryOptions& start_options) {
        if (start_options.display_name.empty() ||
            start_options.local_ip.empty()) {
            return std::unexpected("discovery name and local IP are required");
        }

        asio::error_code error;
        const asio::ip::udp::endpoint bind_endpoint =
            start_options.ipv6
                ? asio::ip::udp::endpoint(asio::ip::udp::v6(),
                                          start_options.port)
                : asio::ip::udp::endpoint(asio::ip::udp::v4(),
                                          start_options.port);

        asio::ip::address group;
        if (start_options.ipv6) {
            group = asio::ip::make_address(start_options.ipv6_group, error);
            if (error) {
                return std::unexpected("invalid IPv6 discovery group: " +
                                       start_options.ipv6_group);
            }
        } else {
            group = asio::ip::make_address(start_options.ipv4_group, error);
            if (error) {
                return std::unexpected("invalid IPv4 discovery group: " +
                                       start_options.ipv4_group);
            }
        }

        receiver.open(bind_endpoint.protocol(), error);
        if (error) {
            return std::unexpected("discovery socket open failed: " +
                                   error.message());
        }

        if (start_options.ipv6) {
            receiver.set_option(asio::ip::v6_only(true), error);
            if (error) {
                receiver.close();
                return std::unexpected("discovery IPv6-only setup failed: " +
                                       error.message());
            }
        }

        receiver.set_option(asio::ip::udp::socket::reuse_address(true), error);
        if (!error) {
            receiver.bind(bind_endpoint, error);
        }
        if (!error && start_options.ipv6) {
            auto group_v6 = group.to_v6();
            group_v6.scope_id(start_options.ipv6_interface_index);
            receiver.set_option(
                asio::ip::multicast::join_group(
                    group_v6, start_options.ipv6_interface_index),
                error);
        } else if (!error && !start_options.ipv6) {
            const auto group_v4 = group.to_v4();
            const auto local_v4 =
                asio::ip::make_address_v4(start_options.local_ip, error);
            if (!error) {
                receiver.set_option(
                    asio::ip::multicast::join_group(group_v4, local_v4),
                    error);
            }
        }
        if (error) {
            receiver.close();
            return std::unexpected("discovery socket bind/join failed: " +
                                   error.message());
        }

        options = start_options;
        self_id = start_options.node_id.empty()
                      ? start_options.display_name + "|" +
                            start_options.local_ip
                      : start_options.node_id;
        running.store(true, std::memory_order_release);

        asio::co_spawn(io, ReceiveLoop(), asio::detached);
        thread = std::thread([this] { io.run(); });

        backage::log(
            LogLevel::info,
            std::format(
                "operation=udp.listen port={} mode={} group={} interface={}", 
                start_options.port,
                start_options.ipv6 ? "IPv6 multicast" : "IPv4 multicast",
                start_options.ipv6 ? start_options.ipv6_group
                                   : start_options.ipv4_group,
                start_options.ipv6 ? start_options.ipv6_interface_index : 0));
        return {};
    }

    void Stop() noexcept {
        running.store(false, std::memory_order_release);
        io.stop();

        if (thread.joinable()) {
            thread.join();
        }

        asio::error_code error;
        receiver.close(error);

        std::lock_guard lock(peers_mutex);
        peers.clear();
    }

    std::expected<void, std::string> Refresh() {
        if (!running.load(std::memory_order_acquire)) {
            return std::unexpected("local discovery is not running");
        }

        asio::post(io, [this] {
            asio::co_spawn(
                io,
                SendPacketAsync(detail::DiscoveryKind::Request, std::nullopt),
                asio::detached);
        });
        return {};
    }

    asio::awaitable<void> SendPacketAsync(
        detail::DiscoveryKind kind,
        std::optional<asio::ip::udp::endpoint> unicast_target,
        std::string target_id = {}, std::string request_id = {},
        std::string target_name = {}, bool ok = false) {
        detail::DiscoveryPacket packet;
        packet.kind = static_cast<std::uint32_t>(kind);
        packet.target_id = std::move(target_id);
        packet.request_id = std::move(request_id);
        packet.target_name = std::move(target_name);
        packet.ok = ok;
        packet.id = self_id;
        packet.name = options.display_name;
        packet.ip = options.local_ip;

        auto encoded = detail::EncodeDiscoveryPacket(packet);
        if (!encoded) {
            backage::log(LogLevel::error,
                         "operation=udp.send result=encode_failed");
            co_return;
        }
        const std::string& buffer = *encoded;

        asio::ip::udp::socket sender(co_await asio::this_coro::executor);
        asio::error_code error;
        sender.open(options.ipv6 ? asio::ip::udp::v6()
                                 : asio::ip::udp::v4(),
                    error);
        if (error) {
            backage::log(LogLevel::error,
                         "operation=udp.send result=socket_open_failed error=" +
                             error.message());
            co_return;
        }

        if (!options.local_ip.empty()) {
            auto local = asio::ip::make_address(options.local_ip, error);
            if (!error) {
                const bool loopback =
                    options.ipv6 ? local.to_v6().is_loopback()
                                 : local.to_v4().is_loopback();
                if (!loopback) {
                    if (options.ipv6) {
                        auto local_v6 = local.to_v6();
                        if (local_v6.is_link_local()) {
                            local_v6.scope_id(options.ipv6_interface_index);
                        }
                        sender.bind(
                            asio::ip::udp::endpoint(local_v6, 0), error);
                    } else {
                        sender.bind(asio::ip::udp::endpoint(local, 0), error);
                    }
                    if (error) {
                        backage::log(
                            LogLevel::warning,
                            std::format(
                                "operation=udp.send family={} "
                                "result=source_bind_failed address={} "
                                "error={} code={}",
                                options.ipv6 ? "IPv6" : "IPv4",
                                options.local_ip, error.message(),
                                error.value()));
                        error.clear();
                    }
                }
            } else {
                error.clear();
            }
        }

        if (!options.ipv6) {
            const auto local_v4 =
                asio::ip::make_address_v4(options.local_ip, error);
            if (!error) {
                sender.set_option(
                    asio::ip::multicast::outbound_interface(local_v4), error);
            }
            if (!error) {
                sender.set_option(asio::ip::multicast::hops(1), error);
            }
            if (error) {
                sender.close();
                backage::log(
                    LogLevel::error,
                    "operation=udp.send result=ipv4_multicast_setup_failed "
                    "error=" +
                        error.message());
                co_return;
            }
        } else {
            if (options.ipv6_interface_index != 0) {
                sender.set_option(
                    asio::ip::multicast::outbound_interface(
                        options.ipv6_interface_index),
                    error);
            }
            if (!error) {
                sender.set_option(asio::ip::multicast::hops(1), error);
            }
            if (error) {
                sender.close();
                backage::log(
                    LogLevel::error,
                    "operation=udp.send result=ipv6_multicast_setup_failed "
                    "error=" +
                        error.message());
                co_return;
            }
        }

        asio::ip::udp::endpoint target;
        if (unicast_target) {
            target = *unicast_target;
        } else {
            asio::ip::address target_address;
            if (options.ipv6) {
                auto group_v6 =
                    asio::ip::make_address_v6(options.ipv6_group, error);
                if (error) {
                    sender.close();
                    backage::log(LogLevel::error,
                                 "operation=udp.send result=invalid_group");
                    co_return;
                }
                group_v6.scope_id(options.ipv6_interface_index);
                target_address = group_v6;
            } else {
                auto group_v4 =
                    asio::ip::make_address_v4(options.ipv4_group, error);
                if (error) {
                    sender.close();
                    backage::log(
                        LogLevel::error,
                        "operation=udp.send result=invalid_ipv4_group");
                    co_return;
                }
                target_address = group_v4;
            }
            target = asio::ip::udp::endpoint(target_address, options.port);
        }

        co_await sender.async_send_to(
            asio::buffer(buffer), target,
            asio::redirect_error(asio::use_awaitable, error));
        sender.close();

        if (error) {
            backage::log(
                LogLevel::error,
                std::format(
                    "operation=udp.send result=failed kind={} target={}:{} "
                    "error={}",
                    FormatKind(kind), target.address().to_string(),
                    target.port(), error.message()));
            co_return;
        }

        backage::log(
            LogLevel::info,
            std::format(
                "operation=udp.send kind={} target={}:{} id={} name={} ip={} "
                "bytes={}",
                FormatKind(kind), target.address().to_string(), target.port(),
                packet.id, packet.name, packet.ip, buffer.size()));
    }

    asio::awaitable<void> ReceiveLoop() {
        std::array<std::byte, 4096> buffer{};

        while (running.load(std::memory_order_acquire)) {
            asio::ip::udp::endpoint remote;
            asio::error_code error;
            const auto received = co_await receiver.async_receive_from(
                asio::buffer(buffer), remote,
                asio::redirect_error(asio::use_awaitable, error));

            if (error) {
                if (!running.load(std::memory_order_acquire)) {
                    break;
                }
                backage::log(
                    LogLevel::warning,
                    "operation=udp.receive result=failed error=" +
                        error.message());
                continue;
            }

            const std::string_view bytes(
                reinterpret_cast<const char*>(buffer.data()), received);
            auto decoded = detail::DecodeDiscoveryPacket(bytes);
            if (!decoded) {
                backage::log(
                    LogLevel::warning,
                    "operation=udp.receive result=decode_failed bytes=" +
                        std::to_string(received));
                continue;
            }

            const auto& packet = *decoded;
            if (packet.version != detail::kDiscoveryVersion) {
                backage::log(
                    LogLevel::warning,
                    std::format(
                        "operation=udp.receive result=version_mismatch "
                        "version={} expected={}",
                        packet.version, detail::kDiscoveryVersion));
                continue;
            }
            if (packet.id.empty() || packet.name.empty() ||
                packet.ip.empty()) {
                backage::log(
                    LogLevel::warning,
                    "operation=udp.receive result=invalid_packet");
                continue;
            }
            if (packet.id == self_id) {
                backage::log(
                    LogLevel::info,
                    std::format(
                        "operation=udp.receive kind={} from={} [{}] id={} "
                        "remote={}:{} self=1 bytes={}",
                        FormatKind(static_cast<detail::DiscoveryKind>(
                            packet.kind)),
                        packet.name, packet.ip, packet.id,
                        remote.address().to_string(), remote.port(), received));
                continue;
            }

            const auto kind =
                static_cast<detail::DiscoveryKind>(packet.kind);
            backage::log(
                LogLevel::info,
                std::format(
                    "operation=udp.receive kind={} from={} [{}] id={} "
                    "remote={}:{} self=0 bytes={}",
                    FormatKind(kind), packet.name, packet.ip, packet.id,
                    remote.address().to_string(), remote.port(), received));

            if (kind == detail::DiscoveryKind::AnonymousHandshake) {
                co_await SendPacketAsync(
                    detail::DiscoveryKind::AnonymousHandshakeReply, remote, {},
                    packet.request_id);
                continue;
            }
            if (kind == detail::DiscoveryKind::RealNameHandshake) {
                const bool matches =
                    packet.target_name == options.display_name;
                co_await SendPacketAsync(
                    detail::DiscoveryKind::RealNameHandshakeReply, remote, {},
                    packet.request_id, {}, matches);
                continue;
            }
            if (kind == detail::DiscoveryKind::AnonymousHandshakeReply ||
                kind == detail::DiscoveryKind::RealNameHandshakeReply) {
                continue;
            }

            if (kind == detail::DiscoveryKind::Request) {
                co_await SendPacketAsync(
                    detail::DiscoveryKind::Response,
                    asio::ip::udp::endpoint(remote.address(), options.port),
                    packet.id);
                co_await SendPacketAsync(detail::DiscoveryKind::Response,
                                         std::nullopt, packet.id);
                continue;
            }
            if (kind == detail::DiscoveryKind::Response &&
                !packet.target_id.empty() &&
                packet.target_id != self_id) {
                backage::log(
                    LogLevel::debug,
                    "operation=udp.receive result=response_for_other_target");
                continue;
            }
            if (kind != detail::DiscoveryKind::Response &&
                kind != detail::DiscoveryKind::Announce) {
                continue;
            }

            std::function<void()> callback;
            {
                std::lock_guard lock(peers_mutex);
                peers[packet.id] = DiscoveryPeer{
                    packet.id,
                    packet.name,
                    packet.ip,
                    options.ipv6,
                    options.ipv6 ? options.ipv6_interface_index : 0,
                };
                callback = update_callback;
            }

            if (callback) {
                callback();
            }
        }
    }

    [[nodiscard]] bool IsRunning() const noexcept {
        return running.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::vector<DiscoveryPeer> Peers() const {
        std::lock_guard lock(peers_mutex);
        std::vector<DiscoveryPeer> result;
        result.reserve(peers.size());
        for (const auto& [id, peer] : peers) {
            (void)id;
            result.push_back(peer);
        }
        std::sort(result.begin(), result.end(),
                  [](const DiscoveryPeer& left, const DiscoveryPeer& right) {
                      if (left.name != right.name) {
                          return left.name < right.name;
                      }
                      return left.ip < right.ip;
                  });
        return result;
    }

    void SetUpdateCallback(std::function<void()> callback) {
        std::lock_guard lock(peers_mutex);
        update_callback = std::move(callback);
    }

    asio::io_context io;
    asio::ip::udp::socket receiver;
    std::thread thread;
    std::atomic<bool> running{false};
    DiscoveryOptions options;
    std::string self_id;
    mutable std::mutex peers_mutex;
    std::map<std::string, DiscoveryPeer> peers;
    std::function<void()> update_callback;
};

LocalDiscovery::LocalDiscovery() = default;

LocalDiscovery::~LocalDiscovery() = default;

LocalDiscovery::LocalDiscovery(LocalDiscovery&&) noexcept = default;

LocalDiscovery& LocalDiscovery::operator=(LocalDiscovery&&) noexcept = default;

std::expected<void, std::string>
LocalDiscovery::Start(const DiscoveryOptions& options) {
    Stop();

    if (options.display_name.empty()) {
        return std::unexpected("discovery display name is required");
    }

    std::string local_ipv4 = options.local_ipv4;
    std::string local_ipv6 = options.local_ipv6;
    if (local_ipv4.empty() && local_ipv6.empty()) {
        if (options.ipv6) {
            local_ipv6 = options.local_ip;
        } else {
            local_ipv4 = options.local_ip;
        }
    }
    if (local_ipv4.empty() && local_ipv6.empty()) {
        return std::unexpected("discovery local address is required");
    }

    if (!local_ipv6.empty()) {
        asio::error_code group_error;
        const auto group =
            asio::ip::make_address(options.ipv6_group, group_error);
        if (group_error || !group.is_v6()) {
            return std::unexpected("invalid IPv6 discovery group: " +
                                   options.ipv6_group);
        }
    }

    const std::string node_id =
        options.node_id.empty()
            ? options.display_name + "|" + local_ipv4 + "|" + local_ipv6
            : options.node_id;
    std::string first_error;

    if (!local_ipv4.empty()) {
        auto implementation = std::make_unique<Impl>();
        if (update_callback_) {
            implementation->SetUpdateCallback(update_callback_);
        }
        auto ipv4_options = options;
        ipv4_options.ipv6 = false;
        ipv4_options.local_ip = local_ipv4;
        ipv4_options.local_ipv4 = local_ipv4;
        ipv4_options.local_ipv6.clear();
        ipv4_options.node_id = node_id;
        auto started = implementation->Start(ipv4_options);
        if (started) {
            ipv4_ = std::move(implementation);
        } else {
            first_error = started.error();
            backage::log(
                LogLevel::warning,
                "operation=udp.listen family=IPv4 result=failed error=" +
                    started.error());
        }
    }

    if (!local_ipv6.empty()) {
        auto implementation = std::make_unique<Impl>();
        if (update_callback_) {
            implementation->SetUpdateCallback(update_callback_);
        }
        auto ipv6_options = options;
        ipv6_options.ipv6 = true;
        ipv6_options.local_ip = local_ipv6;
        ipv6_options.local_ipv4.clear();
        ipv6_options.local_ipv6 = local_ipv6;
        ipv6_options.node_id = node_id;
        auto started = implementation->Start(ipv6_options);
        if (started) {
            ipv6_ = std::move(implementation);
        } else {
            if (first_error.empty()) {
                first_error = started.error();
            }
            backage::log(
                LogLevel::warning,
                "operation=udp.listen family=IPv6 result=failed error=" +
                    started.error());
        }
    }

    if (!ipv4_ && !ipv6_) {
        return std::unexpected(first_error.empty()
                                   ? "local discovery could not start"
                                   : first_error);
    }
    return {};
}

void LocalDiscovery::Stop() noexcept {
    if (ipv4_) {
        ipv4_->Stop();
        ipv4_.reset();
    }
    if (ipv6_) {
        ipv6_->Stop();
        ipv6_.reset();
    }
}

std::expected<void, std::string> LocalDiscovery::Refresh() {
    std::string first_error;
    bool sent = false;

    if (ipv4_) {
        auto result = ipv4_->Refresh();
        if (result) {
            sent = true;
        } else if (first_error.empty()) {
            first_error = result.error();
        }
    }
    if (ipv6_) {
        auto result = ipv6_->Refresh();
        if (result) {
            sent = true;
        } else if (first_error.empty()) {
            first_error = result.error();
        }
    }

    if (sent) {
        return {};
    }
    return std::unexpected(first_error.empty()
                               ? "local discovery is not running"
                               : first_error);
}

bool LocalDiscovery::IsRunning() const noexcept {
    return (ipv4_ && ipv4_->IsRunning()) ||
           (ipv6_ && ipv6_->IsRunning());
}

std::vector<DiscoveryPeer> LocalDiscovery::Peers() const {
    std::map<std::string, DiscoveryPeer> merged;
    if (ipv4_) {
        for (auto& peer : ipv4_->Peers()) {
            merged[peer.id] = std::move(peer);
        }
    }
    if (ipv6_) {
        for (auto& peer : ipv6_->Peers()) {
            merged[peer.id] = std::move(peer);
        }
    }

    std::vector<DiscoveryPeer> result;
    result.reserve(merged.size());
    for (auto& [id, peer] : merged) {
        (void)id;
        result.push_back(std::move(peer));
    }
    std::sort(result.begin(), result.end(),
              [](const DiscoveryPeer& left, const DiscoveryPeer& right) {
                  if (left.name != right.name) {
                      return left.name < right.name;
                  }
                  return left.ip < right.ip;
              });
    return result;
}

void LocalDiscovery::SetUpdateCallback(std::function<void()> callback) {
    update_callback_ = std::move(callback);
    if (ipv4_) {
        ipv4_->SetUpdateCallback(update_callback_);
    }
    if (ipv6_) {
        ipv6_->SetUpdateCallback(update_callback_);
    }
}

}  // namespace backage::discovery
