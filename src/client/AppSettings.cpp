#include "backage/client/AppSettings.hpp"

#include <chrono>
#include <format>
#include <string>
#include <utility>

namespace backage::client {

std::string DefaultDisplayName(Language language) {
    const auto now = std::chrono::system_clock::now();
    const auto since_epoch = now.time_since_epoch();
    const auto microseconds =
        std::chrono::duration_cast<std::chrono::microseconds>(since_epoch)
            .count() %
        1'000'000;
    const auto seconds =
        std::chrono::duration_cast<std::chrono::seconds>(since_epoch).count() %
        60;

    const std::string prefix =
        language == Language::SimplifiedChinese ? "用户" : "User";
    return std::format("{}{:06}{:02}", prefix, microseconds, seconds);
}

AppSettings MakeDefaultSettings(Language language,
                                std::string project_directory) {
    AppSettings settings;
    settings.display_name = DefaultDisplayName(language);
    settings.network_mode = NetworkMode::Ipv6;
    settings.language = language;
    settings.local_discovery_enabled = true;
    settings.ipv6_group = std::string(kDefaultIpv6DiscoveryGroup);
    settings.project_directory = std::move(project_directory);
    return settings;
}

std::string_view ToString(NetworkMode mode) noexcept {
    switch (mode) {
        case NetworkMode::Ipv6:
            return "IPv6";
        case NetworkMode::Ipv4:
            return "IPv4";
    }
    return "IPv6";
}

std::string_view ToString(Language language) noexcept {
    switch (language) {
        case Language::SimplifiedChinese:
            return "简体中文";
        case Language::English:
            return "English";
    }
    return "English";
}

}  // namespace backage::client
