#pragma once

#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "backage/client/AppSettings.hpp"

namespace backage::client {

class SettingsStore {
public:
    explicit SettingsStore(std::filesystem::path database_path);
    ~SettingsStore();

    SettingsStore(SettingsStore&&) noexcept;
    SettingsStore& operator=(SettingsStore&&) noexcept;
    SettingsStore(const SettingsStore&) = delete;
    SettingsStore& operator=(const SettingsStore&) = delete;

    [[nodiscard]] std::expected<std::optional<AppSettings>, std::string>
    Load();

    [[nodiscard]] std::expected<void, std::string>
    Save(const AppSettings& settings);

    [[nodiscard]] const std::filesystem::path& DatabasePath() const noexcept;

private:
    struct Impl;

    std::unique_ptr<Impl> impl_;
};

}  // namespace backage::client
