#include "backage/client/Client.hpp"

#include <cstring>
#include <format>
#include <utility>
#include <vector>

#include "backage/Version.hpp"

namespace backage::client {

Client::Client(ClientConfig config) : config_(std::move(config)) {}

const ClientConfig& Client::Config() const noexcept {
    return config_;
}

std::string Client::Endpoint() const {
    return std::format("{}:{}", config_.host, config_.port);
}

protocol::BackageMessage Client::MakeHello() const {
    const std::string text =
        std::format(R"({{"client":"{}","version":"{}"}})", kProjectName,
                    kVersion);

    protocol::BackageMessage message;
    message.Header.Type =
        static_cast<std::uint32_t>(protocol::BackgeType::CTS_HELLO);
    message.Payload.resize(text.size());
    std::memcpy(message.Payload.data(), text.data(), text.size());
    return message;
}

}  // namespace backage::client
