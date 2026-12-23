#include "TuiHelpers.hpp"

#include <algorithm>
#include <cctype>

namespace backage::tui {

std::filesystem::path PathFromUtf8(std::string_view value) {
    return std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(value.data()), value.size()));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const auto value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()),
                       value.size());
}

net::LocalAddress SelectAddress(
    const std::vector<net::LocalAddress>& addresses, bool ipv6,
    std::string_view fallback) {
    for (const auto& entry : addresses) {
        if (entry.is_ipv6 == ipv6) {
            return entry;
        }
    }
    return {std::string(fallback), ipv6, 0};
}

bool IsHexGroup(std::string_view text) {
    if (text.size() != 4) {
        return false;
    }
    return std::all_of(text.begin(), text.end(), [](unsigned char c) {
        return std::isxdigit(c) != 0;
    });
}

std::array<std::string, 3> SplitIpv6Group(std::string_view group) {
    std::array<std::string, 3> parts{"3c5f", "b27a", "85ad"};
    const auto marker = group.find("::");
    if (marker == std::string_view::npos) {
        return parts;
    }

    std::string_view suffix = group.substr(marker + 2);
    std::size_t index = 0;
    while (index < parts.size() && !suffix.empty()) {
        const auto colon = suffix.find(':');
        const std::string_view part = suffix.substr(0, colon);
        if (!part.empty()) {
            parts[index++] = std::string(part);
        }
        if (colon == std::string_view::npos) {
            break;
        }
        suffix.remove_prefix(colon + 1);
    }
    return parts;
}

std::string JoinIpv6Group(const std::array<std::string, 3>& parts) {
    return "ff02::" + parts[0] + ":" + parts[1] + ":" + parts[2];
}

}  // namespace backage::tui
