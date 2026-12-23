#include "backage/client/Paths.hpp"

#include "backage/Paths.hpp"

namespace backage::client {

std::filesystem::path GetExecutableDirectory() {
    return backage::GetExecutableDirectory();
}

}  // namespace backage::client
