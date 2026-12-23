#include "DiscoveryPacket.hpp"

#include <glaze/msgpack.hpp>

namespace glz {

template <>
struct meta<backage::discovery::detail::DiscoveryPacket> {
    using T = backage::discovery::detail::DiscoveryPacket;
    static constexpr auto value =
        object("version", &T::version, "kind", &T::kind, "target_id",
               &T::target_id, "request_id", &T::request_id, "target_name",
               &T::target_name, "ok", &T::ok, "id", &T::id, "name", &T::name,
               "ip", &T::ip);
};

}  // namespace glz

namespace backage::discovery::detail {

std::expected<std::string, std::string>
EncodeDiscoveryPacket(const DiscoveryPacket& packet) {
    std::string buffer;
    const auto error = glz::write_msgpack(packet, buffer);
    if (error) {
        return std::unexpected("msgpack discovery encode failed");
    }
    return buffer;
}

std::expected<DiscoveryPacket, std::string>
DecodeDiscoveryPacket(std::string_view bytes) {
    DiscoveryPacket packet;
    const auto error = glz::read_msgpack(packet, bytes);
    if (error) {
        return std::unexpected("msgpack discovery decode failed");
    }
    return packet;
}

}  // namespace backage::discovery::detail
