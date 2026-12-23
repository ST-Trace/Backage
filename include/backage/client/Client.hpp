#pragma once

#include <cstdint>
#include <string>

#include "backage/protocol/Message.hpp"

namespace backage::client {

struct ClientConfig {
    std::string host{"127.0.0.1"};
    std::uint16_t port{27015};
};

class Client {
public:
    explicit Client(ClientConfig config);

    [[nodiscard]] const ClientConfig& Config() const noexcept;
    [[nodiscard]] std::string Endpoint() const;

    // Builds the protocol handshake that a transport will eventually send.
    [[nodiscard]] protocol::BackageMessage MakeHello() const;

private:
    ClientConfig config_;
};

}  // namespace backage::client
