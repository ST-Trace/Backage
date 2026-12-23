#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace backage::discovery::detail {

inline constexpr std::uint32_t kDiscoveryVersion{4};

enum class DiscoveryKind : std::uint32_t {
    Announce = 1,
    Request = 2,
    Response = 3,
    AnonymousHandshake = 4,
    AnonymousHandshakeReply = 5,
    RealNameHandshake = 6,
    RealNameHandshakeReply = 7,
};

struct DiscoveryPacket {
    std::uint32_t version{kDiscoveryVersion};
    std::uint32_t kind{static_cast<std::uint32_t>(DiscoveryKind::Announce)};
    std::string target_id;
    std::string request_id;
    std::string target_name;
    bool ok{};
    std::string id;
    std::string name;
    std::string ip;
};

[[nodiscard]] std::expected<std::string, std::string>
EncodeDiscoveryPacket(const DiscoveryPacket& packet);

[[nodiscard]] std::expected<DiscoveryPacket, std::string>
DecodeDiscoveryPacket(std::string_view bytes);

}  // namespace backage::discovery::detail
