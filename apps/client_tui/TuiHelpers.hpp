#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "backage/net/Address.hpp"

namespace backage::tui {

[[nodiscard]] net::LocalAddress SelectAddress(
    const std::vector<net::LocalAddress>& addresses, bool ipv6,
    std::string_view fallback);

[[nodiscard]] std::filesystem::path PathFromUtf8(std::string_view value);
[[nodiscard]] std::string PathToUtf8(const std::filesystem::path& path);

[[nodiscard]] bool IsHexGroup(std::string_view text);
[[nodiscard]] std::array<std::string, 3> SplitIpv6Group(std::string_view group);
[[nodiscard]] std::string JoinIpv6Group(const std::array<std::string, 3>& parts);

}  // namespace backage::tui
