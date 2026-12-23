#pragma once

namespace backage::server_app {

class ServerApplication {
public:
    [[nodiscard]] int Run(int argc, char** argv);
};

}  // namespace backage::server_app
