#pragma once

namespace backage::cli {

class ClientCliApplication {
public:
    [[nodiscard]] int Run(int argc, char** argv);
};

}  // namespace backage::cli
