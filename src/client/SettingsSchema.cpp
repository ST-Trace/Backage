#include "SettingsSchema.hpp"

#include <sqlite3.h>

#include <memory>
#include <string>
#include <string_view>

namespace backage::client::detail {
namespace {

std::expected<bool, std::string> HasColumn(sqlite3* database,
                                           std::string_view column) {
    sqlite3_stmt* raw_statement = nullptr;
    if (sqlite3_prepare_v2(database, "PRAGMA table_info(client_settings);", -1,
                           &raw_statement, nullptr) != SQLITE_OK) {
        return std::unexpected(
            SqliteError(database, "inspect settings schema"));
    }

    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(
        raw_statement, sqlite3_finalize);
    int step = SQLITE_ROW;
    while ((step = sqlite3_step(statement.get())) == SQLITE_ROW) {
        const auto* name = sqlite3_column_text(statement.get(), 1);
        if (name != nullptr &&
            std::string_view(reinterpret_cast<const char*>(name)) == column) {
            return true;
        }
    }
    if (step != SQLITE_DONE) {
        return std::unexpected(
            SqliteError(database, "inspect settings schema"));
    }
    return false;
}

std::expected<void, std::string> AddColumn(sqlite3* database,
                                           std::string_view column,
                                           const char* definition) {
    auto present = HasColumn(database, column);
    if (!present) {
        return std::unexpected(present.error());
    }
    if (*present) {
        return {};
    }

    const std::string sql =
        "ALTER TABLE client_settings ADD COLUMN " + std::string(definition) +
        ";";
    char* error_message = nullptr;
    if (sqlite3_exec(database, sql.c_str(), nullptr, nullptr, &error_message) !=
        SQLITE_OK) {
        std::string message = error_message != nullptr
                                  ? error_message
                                  : "schema migration failed";
        sqlite3_free(error_message);
        return std::unexpected("migrate settings: " + message);
    }
    return {};
}

}  // namespace

std::string SqliteError(sqlite3* database, std::string_view prefix) {
    return std::string(prefix) + ": " +
           (database != nullptr ? sqlite3_errmsg(database) : "unknown error");
}

std::expected<sqlite3*, std::string>
OpenSettingsDatabase(const std::filesystem::path& path) {
    const auto utf8_path = path.u8string();
    const std::string utf8_path_text(
        reinterpret_cast<const char*>(utf8_path.data()), utf8_path.size());

    sqlite3* database = nullptr;
    const int result = sqlite3_open_v2(
        utf8_path_text.c_str(), &database,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    if (result != SQLITE_OK) {
        const std::string message =
            SqliteError(database, "open " + utf8_path_text);
        if (database != nullptr) {
            sqlite3_close(database);
        }
        return std::unexpected(message);
    }

    sqlite3_busy_timeout(database, 3000);

    constexpr const char* schema =
        "CREATE TABLE IF NOT EXISTS client_settings ("
        "  id INTEGER PRIMARY KEY CHECK (id = 1),"
        "  name TEXT NOT NULL,"
        "  network_mode INTEGER NOT NULL,"
        "  language INTEGER NOT NULL DEFAULT 0,"
        "  local_discovery INTEGER NOT NULL DEFAULT 1,"
        "  ipv6_group TEXT NOT NULL DEFAULT 'ff02::3c5f:b27a:85ad',"
        "  project_directory TEXT NOT NULL DEFAULT ''"
        ");";
    char* error_message = nullptr;
    const int schema_result =
        sqlite3_exec(database, schema, nullptr, nullptr, &error_message);
    if (schema_result != SQLITE_OK) {
        std::string message = error_message != nullptr
                                  ? error_message
                                  : "schema creation failed";
        sqlite3_free(error_message);
        sqlite3_close(database);
        return std::unexpected("create settings table: " + message);
    }

    auto migrated = EnsureSettingsColumns(database);
    if (!migrated) {
        sqlite3_close(database);
        return std::unexpected(migrated.error());
    }

    return database;
}

std::expected<void, std::string> EnsureSettingsColumns(sqlite3* database) {
    auto language = AddColumn(database, "language",
                              "language INTEGER NOT NULL DEFAULT 0");
    if (!language) {
        return std::unexpected(language.error());
    }

    auto discovery = AddColumn(
        database, "local_discovery", "local_discovery INTEGER NOT NULL DEFAULT 1");
    if (!discovery) {
        return std::unexpected(discovery.error());
    }

    auto group =
        AddColumn(database, "ipv6_group",
                  "ipv6_group TEXT NOT NULL DEFAULT 'ff02::3c5f:b27a:85ad'");
    if (!group) {
        return std::unexpected(group.error());
    }

    auto project = AddColumn(database, "project_directory",
                             "project_directory TEXT NOT NULL DEFAULT ''");
    if (!project) {
        return std::unexpected(project.error());
    }

    return {};
}

}  // namespace backage::client::detail
