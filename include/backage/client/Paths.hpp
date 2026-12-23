#pragma once

#include <filesystem>

namespace backage::client {

// Directory containing the running executable.  Falls back to the current
// working directory if the platform cannot resolve the executable path.
[[nodiscard]] std::filesystem::path GetExecutableDirectory();

}  // namespace backage::client
