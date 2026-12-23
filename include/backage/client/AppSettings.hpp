#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace backage::client {

inline constexpr std::size_t kMaxDisplayNameBytes = 128;
inline constexpr std::string_view kDefaultIpv6DiscoveryGroup{
    "ff02::3c5f:b27a:85ad"};

enum class NetworkMode : std::uint8_t {
    Ipv6 = 0,
    Ipv4 = 1,
};

enum class Language : std::uint8_t {
    SimplifiedChinese = 0,
    English = 1,
};

struct AppSettings {
    std::string display_name;
    NetworkMode network_mode{NetworkMode::Ipv6};
    Language language{Language::English};
    bool local_discovery_enabled{true};
    std::string ipv6_group{std::string(kDefaultIpv6DiscoveryGroup)};
    std::string project_directory;
};

[[nodiscard]] std::string DefaultDisplayName(Language language);
[[nodiscard]] AppSettings MakeDefaultSettings(
    Language language, std::string project_directory);
[[nodiscard]] std::string_view ToString(NetworkMode mode) noexcept;
[[nodiscard]] std::string_view ToString(Language language) noexcept;

}  // namespace backage::client
