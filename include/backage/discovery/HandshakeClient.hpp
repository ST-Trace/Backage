#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace backage::discovery {

enum class HandshakeMode : std::uint8_t {
    Anonymous = 0,
    RealName = 1,
};

enum class HandshakeStatus : std::uint8_t {
    Online,
    NotFound,
    NameMismatch,
    Error,
};

struct HandshakeTarget {
    bool ipv6{};
    std::string address;
    std::string expected_name;
    std::string local_name;
    std::string local_address;
    unsigned int interface_index{};
    std::uint16_t port{};
};

struct HandshakeResult {
    HandshakeStatus status{HandshakeStatus::NotFound};
    std::string responder_name;
    std::string error;
};

class HandshakeClient {
public:
    // Sends one handshake request to target.address:port and waits for a
    // matching reply.  The socket is ephemeral; the target replies to its
    // source endpoint, so no discovery port is consumed on the caller side.
    [[nodiscard]] static HandshakeResult Probe(
        const HandshakeTarget& target, HandshakeMode mode,
        std::chrono::milliseconds timeout =
            std::chrono::milliseconds(1200));
};

}  // namespace backage::discovery
