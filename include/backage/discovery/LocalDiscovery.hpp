#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace backage::discovery {

inline constexpr std::uint16_t kDefaultDiscoveryPort{3901};
inline constexpr std::string_view kDefaultIpv4Group{"239.255.0.39"};
inline constexpr std::string_view kDefaultIpv6Group{
    "ff02::3c5f:b27a:85ad"};

struct DiscoveryOptions {
    // Kept for compatibility with the selected UI mode. Discovery listens on
    // both address families whenever the corresponding local address is set.
    bool ipv6{true};
    std::string ipv4_group{std::string(kDefaultIpv4Group)};
    std::string ipv6_group{std::string(kDefaultIpv6Group)};
    std::string display_name;
    std::string local_ip;
    std::string local_ipv4;
    std::string local_ipv6;
    std::string node_id;
    unsigned int ipv6_interface_index{};
    std::uint16_t port{kDefaultDiscoveryPort};
};

struct DiscoveryPeer {
    std::string id;
    std::string name;
    std::string ip;
    bool ipv6{};
    std::uint32_t interface_index{};
};

class LocalDiscovery {
public:
    LocalDiscovery();
    ~LocalDiscovery();

    LocalDiscovery(LocalDiscovery&&) noexcept;
    LocalDiscovery& operator=(LocalDiscovery&&) noexcept;
    LocalDiscovery(const LocalDiscovery&) = delete;
    LocalDiscovery& operator=(const LocalDiscovery&) = delete;

    [[nodiscard]] std::expected<void, std::string>
    Start(const DiscoveryOptions& options);

    void Stop() noexcept;

    [[nodiscard]] std::expected<void, std::string> Refresh();

    [[nodiscard]] bool IsRunning() const noexcept;
    [[nodiscard]] std::vector<DiscoveryPeer> Peers() const;

    void SetUpdateCallback(std::function<void()> callback);

private:
    struct Impl;

    std::unique_ptr<Impl> ipv4_;
    std::unique_ptr<Impl> ipv6_;
    std::function<void()> update_callback_;
};

}  // namespace backage::discovery
