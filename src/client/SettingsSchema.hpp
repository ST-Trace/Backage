#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

struct sqlite3;

namespace backage::client::detail {

[[nodiscard]] std::string SqliteError(sqlite3* database,
                                      std::string_view prefix);

[[nodiscard]] std::expected<sqlite3*, std::string>
OpenSettingsDatabase(const std::filesystem::path& path);

[[nodiscard]] std::expected<void, std::string>
EnsureSettingsColumns(sqlite3* database);

}  // namespace backage::client::detail
