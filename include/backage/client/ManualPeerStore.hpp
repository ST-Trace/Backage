#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace backage::client {

enum class PeerMode : std::uint8_t {
    Anonymous = 0,
    RealName = 1,
};

enum class PeerFamily : std::uint8_t {
    Ipv4 = 0,
    Ipv6 = 1,
};

struct ManualPeer {
    std::int64_t id{};
    PeerMode mode{PeerMode::Anonymous};
    PeerFamily family{PeerFamily::Ipv4};
    std::string address;
    std::string name;
};

class ManualPeerStore {
public:
    explicit ManualPeerStore(std::filesystem::path database_path);
    ~ManualPeerStore();

    ManualPeerStore(ManualPeerStore&&) noexcept;
    ManualPeerStore& operator=(ManualPeerStore&&) noexcept;
    ManualPeerStore(const ManualPeerStore&) = delete;
    ManualPeerStore& operator=(const ManualPeerStore&) = delete;

    [[nodiscard]] std::expected<std::vector<ManualPeer>, std::string> Load();
    [[nodiscard]] std::expected<std::int64_t, std::string>
    Add(const ManualPeer& peer);
    [[nodiscard]] std::expected<void, std::string> Remove(std::int64_t id);

private:
    struct Impl;

    std::unique_ptr<Impl> impl_;
};

}  // namespace backage::client
