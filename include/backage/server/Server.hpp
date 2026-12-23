#pragma once

#include <cstdint>
#include <string>

namespace backage::server {

struct ServerConfig {
    std::string bind_address{"127.0.0.1"};
    std::uint16_t port{27015};
};

class Server {
public:
    explicit Server(ServerConfig config);

    [[nodiscard]] const ServerConfig& Config() const noexcept;
    [[nodiscard]] std::string Endpoint() const;

    // Runs the Asio TCP accept loop for the test server.
    [[nodiscard]] int Run();

private:
    ServerConfig config_;
};

}  // namespace backage::server
