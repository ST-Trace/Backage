#include "backage/client/SettingsStore.hpp"

#include <sqlite3.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "SettingsSchema.hpp"

namespace backage::client {
namespace {

bool IsValidLanguage(Language language) noexcept {
    return language == Language::SimplifiedChinese ||
           language == Language::English;
}

bool IsValidNetworkMode(NetworkMode mode) noexcept {
    return mode == NetworkMode::Ipv6 || mode == NetworkMode::Ipv4;
}

std::expected<void, std::string> ValidateSettings(const AppSettings& settings) {
    if (settings.display_name.empty()) {
        return std::unexpected("display name must not be empty");
    }
    if (settings.display_name.size() > kMaxDisplayNameBytes) {
        return std::unexpected("display name exceeds 128 UTF-8 bytes");
    }
    if (!IsValidNetworkMode(settings.network_mode)) {
        return std::unexpected("invalid network mode");
    }
    if (!IsValidLanguage(settings.language)) {
        return std::unexpected("invalid language");
    }
    return {};
}

}  // namespace

struct SettingsStore::Impl {
    explicit Impl(std::filesystem::path path) : database_path(std::move(path)) {}

    ~Impl() {
        if (database != nullptr) {
            sqlite3_close(database);
        }
    }

    std::expected<void, std::string> EnsureOpen() {
        if (database != nullptr) {
            return {};
        }

        auto opened = detail::OpenSettingsDatabase(database_path);
        if (!opened) {
            return std::unexpected(opened.error());
        }
        database = *opened;
        return {};
    }

    std::filesystem::path database_path;
    sqlite3* database{nullptr};
};

SettingsStore::SettingsStore(std::filesystem::path database_path)
    : impl_(std::make_unique<Impl>(std::move(database_path))) {}

SettingsStore::~SettingsStore() = default;

SettingsStore::SettingsStore(SettingsStore&&) noexcept = default;

SettingsStore& SettingsStore::operator=(SettingsStore&&) noexcept = default;

const std::filesystem::path& SettingsStore::DatabasePath() const noexcept {
    return impl_->database_path;
}

std::expected<std::optional<AppSettings>, std::string>
SettingsStore::Load() {
    auto opened = impl_->EnsureOpen();
    if (!opened) {
        return std::unexpected(opened.error());
    }

    constexpr const char* select_sql =
        "SELECT name, network_mode, language, local_discovery, ipv6_group, "
        "project_directory FROM client_settings WHERE id = 1;";
    sqlite3_stmt* raw_statement = nullptr;
    if (sqlite3_prepare_v2(impl_->database, select_sql, -1, &raw_statement,
                           nullptr) != SQLITE_OK) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "prepare settings query"));
    }

    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(
        raw_statement, sqlite3_finalize);

    const int step = sqlite3_step(statement.get());
    if (step == SQLITE_DONE) {
        return std::optional<AppSettings>{};
    }
    if (step != SQLITE_ROW) {
        return std::unexpected(detail::SqliteError(impl_->database, "read settings"));
    }

    const auto* text = sqlite3_column_text(statement.get(), 0);
    const int length = sqlite3_column_bytes(statement.get(), 0);
    if (text == nullptr || length <= 0 ||
        static_cast<std::size_t>(length) > kMaxDisplayNameBytes) {
        return std::optional<AppSettings>{};
    }

    AppSettings settings;
    settings.display_name.assign(reinterpret_cast<const char*>(text),
                                 static_cast<std::size_t>(length));

    settings.network_mode =
        sqlite3_column_int(statement.get(), 1) ==
                static_cast<int>(NetworkMode::Ipv4)
            ? NetworkMode::Ipv4
            : NetworkMode::Ipv6;
    settings.language =
        sqlite3_column_int(statement.get(), 2) ==
                static_cast<int>(Language::SimplifiedChinese)
            ? Language::SimplifiedChinese
            : Language::English;
    settings.local_discovery_enabled =
        sqlite3_column_int(statement.get(), 3) != 0;

    const auto* group = sqlite3_column_text(statement.get(), 4);
    const int group_length = sqlite3_column_bytes(statement.get(), 4);
    if (group != nullptr && group_length > 0) {
        settings.ipv6_group.assign(reinterpret_cast<const char*>(group),
                                   static_cast<std::size_t>(group_length));
        if (settings.ipv6_group == "ff32::3c5f:b27a:85ad") {
            settings.ipv6_group = std::string(kDefaultIpv6DiscoveryGroup);
        }
    } else {
        settings.ipv6_group = std::string(kDefaultIpv6DiscoveryGroup);
    }

    const auto* project = sqlite3_column_text(statement.get(), 5);
    const int project_length = sqlite3_column_bytes(statement.get(), 5);
    if (project != nullptr && project_length > 0) {
        settings.project_directory.assign(
            reinterpret_cast<const char*>(project),
            static_cast<std::size_t>(project_length));
    }

    return std::optional<AppSettings>{std::move(settings)};
}

std::expected<void, std::string>
SettingsStore::Save(const AppSettings& settings) {
    auto validation = ValidateSettings(settings);
    if (!validation) {
        return std::unexpected(validation.error());
    }

    auto opened = impl_->EnsureOpen();
    if (!opened) {
        return std::unexpected(opened.error());
    }

    constexpr const char* sql =
        "INSERT OR REPLACE INTO client_settings "
        "(id, name, network_mode, language, local_discovery, ipv6_group, "
        "project_directory) VALUES (1, ?, ?, ?, ?, ?, ?);";
    sqlite3_stmt* raw_statement = nullptr;
    if (sqlite3_prepare_v2(impl_->database, sql, -1, &raw_statement, nullptr) !=
        SQLITE_OK) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "prepare settings save"));
    }

    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(
        raw_statement, sqlite3_finalize);

    if (sqlite3_bind_text(statement.get(), 1, settings.display_name.c_str(),
                          static_cast<int>(settings.display_name.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_int(statement.get(), 2,
                         static_cast<int>(settings.network_mode)) != SQLITE_OK ||
        sqlite3_bind_int(statement.get(), 3,
                         static_cast<int>(settings.language)) != SQLITE_OK ||
        sqlite3_bind_int(statement.get(), 4,
                         settings.local_discovery_enabled ? 1 : 0) != SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 5, settings.ipv6_group.c_str(),
                          static_cast<int>(settings.ipv6_group.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 6,
                          settings.project_directory.c_str(),
                          static_cast<int>(settings.project_directory.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK) {
        return std::unexpected(detail::SqliteError(impl_->database, "bind settings"));
    }

    if (sqlite3_step(statement.get()) != SQLITE_DONE) {
        return std::unexpected(detail::SqliteError(impl_->database, "save settings"));
    }

    return {};
}

}  // namespace backage::client
