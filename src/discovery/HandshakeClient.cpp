#include "backage/discovery/HandshakeClient.hpp"

#include <asio.hpp>

#include <array>
#include <chrono>
#include <format>
#include <string>
#include <string_view>
#include <thread>

#include "DiscoveryPacket.hpp"
#include "backage/Log.hpp"

namespace backage::discovery {
namespace {

std::string NewRequestId() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::format("{:016x}",
                       static_cast<unsigned long long>(
                           std::chrono::duration_cast<std::chrono::nanoseconds>(
                               now)
                               .count()));
}

std::string_view StatusName(HandshakeStatus status) {
    switch (status) {
        case HandshakeStatus::Online:
            return "online";
        case HandshakeStatus::NotFound:
            return "not_found";
        case HandshakeStatus::NameMismatch:
            return "name_mismatch";
        case HandshakeStatus::Error:
            return "error";
    }
    return "unknown";
}

}  // namespace

HandshakeResult HandshakeClient::Probe(const HandshakeTarget& target,
                                       HandshakeMode mode,
                                       std::chrono::milliseconds timeout) {
    HandshakeResult result;
    if (target.address.empty() || target.port == 0) {
        result.status = HandshakeStatus::Error;
        result.error = "handshake target address or port is empty";
        return result;
    }

    asio::io_context io;
    asio::error_code error;
    asio::ip::udp::socket socket(io);
    socket.open(target.ipv6 ? asio::ip::udp::v6() : asio::ip::udp::v4(),
                error);
    if (error) {
        result.status = HandshakeStatus::Error;
        result.error = error.message();
        return result;
    }

    if (!target.local_address.empty()) {
        auto local = asio::ip::make_address(target.local_address, error);
        if (!error) {
            if (target.ipv6) {
                auto local_v6 = local.to_v6();
                if (local_v6.is_link_local()) {
                    local_v6.scope_id(target.interface_index);
                }
                socket.bind(asio::ip::udp::endpoint(local_v6, 0), error);
            } else {
                socket.bind(asio::ip::udp::endpoint(local, 0), error);
            }
            if (error) {
                socket.close();
                result.status = HandshakeStatus::Error;
                result.error = "handshake source bind failed: " +
                               error.message();
                return result;
            }
        }
    }

    asio::ip::address target_address =
        asio::ip::make_address(target.address, error);
    if (error) {
        socket.close();
        result.status = HandshakeStatus::Error;
        result.error = "invalid handshake target: " + target.address;
        return result;
    }
    if (target.ipv6) {
        auto target_v6 = target_address.to_v6();
        if (target_v6.is_link_local()) {
            target_v6.scope_id(target.interface_index);
        }
        target_address = target_v6;
    }

    const std::string request_id = NewRequestId();
    detail::DiscoveryPacket request;
    request.kind = static_cast<std::uint32_t>(
        mode == HandshakeMode::Anonymous
            ? detail::DiscoveryKind::AnonymousHandshake
            : detail::DiscoveryKind::RealNameHandshake);
    request.request_id = request_id;
    request.target_name =
        mode == HandshakeMode::RealName ? target.expected_name : "";
    request.id = request_id;
    request.name = target.local_name.empty() ? "handshake-client"
                                             : target.local_name;
    request.ip = target.local_address;

    auto encoded = detail::EncodeDiscoveryPacket(request);
    if (!encoded) {
        socket.close();
        result.status = HandshakeStatus::Error;
        result.error = encoded.error();
        return result;
    }

    const asio::ip::udp::endpoint endpoint(target_address, target.port);
    backage::log(
        LogLevel::info,
        std::format(
            "operation=udp.handshake.send mode={} target={}:{} local={} "
            "request_id={}",
            mode == HandshakeMode::Anonymous ? "anonymous" : "realname",
            endpoint.address().to_string(), endpoint.port(),
            target.local_address, request_id));

    socket.send_to(asio::buffer(*encoded), endpoint, 0, error);
    if (error) {
        socket.close();
        backage::log(
            LogLevel::error,
            "operation=udp.handshake.result result=send_failed target=" +
                target.address + ":" + std::to_string(target.port) +
                " error=" + error.message());
        result.status = HandshakeStatus::Error;
        result.error = "handshake send failed: " + error.message();
        return result;
    }

    socket.non_blocking(true, error);
    if (error) {
        socket.close();
        result.status = HandshakeStatus::Error;
        result.error = "handshake non-blocking setup failed: " +
                       error.message();
        return result;
    }

    const auto deadline = std::chrono::steady_clock::now() + timeout;
    std::array<std::byte, 4096> buffer{};

    while (std::chrono::steady_clock::now() < deadline) {
        asio::ip::udp::endpoint remote;
        asio::error_code receive_error;
        const auto received = socket.receive_from(
            asio::buffer(buffer), remote, 0, receive_error);

        if (receive_error == asio::error::would_block ||
            receive_error == asio::error::try_again) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }
        if (receive_error) {
            if (receive_error == asio::error::connection_refused ||
                receive_error == asio::error::connection_reset ||
                receive_error == asio::error::host_unreachable ||
                receive_error == asio::error::network_unreachable) {
                result.status = HandshakeStatus::NotFound;
            } else {
                result.status = HandshakeStatus::Error;
                result.error = receive_error.message();
            }
            break;
        }

        const std::string_view bytes(
            reinterpret_cast<const char*>(buffer.data()), received);
        auto decoded = detail::DecodeDiscoveryPacket(bytes);
        if (!decoded ||
            decoded->version != detail::kDiscoveryVersion ||
            decoded->request_id != request_id) {
            continue;
        }

        const auto kind =
            static_cast<detail::DiscoveryKind>(decoded->kind);
        if (kind == detail::DiscoveryKind::AnonymousHandshakeReply) {
            result.status = HandshakeStatus::Online;
            result.responder_name = decoded->name;
            break;
        }
        if (kind == detail::DiscoveryKind::RealNameHandshakeReply) {
            result.status = decoded->ok ? HandshakeStatus::Online
                                        : HandshakeStatus::NameMismatch;
            result.responder_name = decoded->name;
            break;
        }
    }

    socket.close();
    backage::log(
        LogLevel::info,
        std::format(
            "operation=udp.handshake.result result={} mode={} target={}:{} "
            "name={} error={}",
            StatusName(result.status),
            mode == HandshakeMode::Anonymous ? "anonymous" : "realname",
            target.address, target.port, result.responder_name,
            result.error));
    return result;
}

}  // namespace backage::discovery
