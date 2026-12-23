#include "backage/client/ManualPeerStore.hpp"

#include <sqlite3.h>

#include <memory>
#include <string>
#include <utility>

#include "SettingsSchema.hpp"

namespace backage::client {

struct ManualPeerStore::Impl {
    explicit Impl(std::filesystem::path path)
        : database_path(std::move(path)) {}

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

        constexpr const char* schema =
            "CREATE TABLE IF NOT EXISTS manual_peers ("
            "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  mode INTEGER NOT NULL,"
            "  family INTEGER NOT NULL,"
            "  address TEXT NOT NULL,"
            "  name TEXT NOT NULL,"
            "  UNIQUE(mode, family, address, name)"
            ");";
        char* error_message = nullptr;
        if (sqlite3_exec(database, schema, nullptr, nullptr, &error_message) !=
            SQLITE_OK) {
            std::string message = error_message != nullptr
                                      ? error_message
                                      : "manual peer schema failed";
            sqlite3_free(error_message);
            sqlite3_close(database);
            database = nullptr;
            return std::unexpected("create manual peer table: " + message);
        }
        return {};
    }

    std::filesystem::path database_path;
    sqlite3* database{nullptr};
};

ManualPeerStore::ManualPeerStore(std::filesystem::path database_path)
    : impl_(std::make_unique<Impl>(std::move(database_path))) {}

ManualPeerStore::~ManualPeerStore() = default;

ManualPeerStore::ManualPeerStore(ManualPeerStore&&) noexcept = default;

ManualPeerStore& ManualPeerStore::operator=(ManualPeerStore&&) noexcept =
    default;

std::expected<std::vector<ManualPeer>, std::string> ManualPeerStore::Load() {
    auto opened = impl_->EnsureOpen();
    if (!opened) {
        return std::unexpected(opened.error());
    }

    constexpr const char* sql =
        "SELECT id, mode, family, address, name FROM manual_peers "
        "ORDER BY mode, family, address, name;";
    sqlite3_stmt* raw_statement = nullptr;
    if (sqlite3_prepare_v2(impl_->database, sql, -1, &raw_statement, nullptr) !=
        SQLITE_OK) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "prepare manual peer load"));
    }

    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(
        raw_statement, sqlite3_finalize);
    std::vector<ManualPeer> peers;
    int step = SQLITE_ROW;
    while ((step = sqlite3_step(statement.get())) == SQLITE_ROW) {
        ManualPeer peer;
        peer.id = sqlite3_column_int64(statement.get(), 0);
        peer.mode = sqlite3_column_int(statement.get(), 1) ==
                            static_cast<int>(PeerMode::RealName)
                        ? PeerMode::RealName
                        : PeerMode::Anonymous;
        peer.family = sqlite3_column_int(statement.get(), 2) ==
                              static_cast<int>(PeerFamily::Ipv6)
                          ? PeerFamily::Ipv6
                          : PeerFamily::Ipv4;
        const auto* address = sqlite3_column_text(statement.get(), 3);
        const auto* name = sqlite3_column_text(statement.get(), 4);
        peer.address = address != nullptr
                           ? reinterpret_cast<const char*>(address)
                           : "";
        peer.name =
            name != nullptr ? reinterpret_cast<const char*>(name) : "";
        peers.push_back(std::move(peer));
    }
    if (step != SQLITE_DONE) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "read manual peers"));
    }
    return peers;
}

std::expected<std::int64_t, std::string>
ManualPeerStore::Add(const ManualPeer& peer) {
    auto opened = impl_->EnsureOpen();
    if (!opened) {
        return std::unexpected(opened.error());
    }
    if (peer.address.empty()) {
        return std::unexpected("peer address must not be empty");
    }
    if (peer.mode == PeerMode::RealName && peer.name.empty()) {
        return std::unexpected("real-name peer name must not be empty");
    }

    constexpr const char* sql =
        "INSERT INTO manual_peers (mode, family, address, name) "
        "VALUES (?, ?, ?, ?);";
    sqlite3_stmt* raw_statement = nullptr;
    if (sqlite3_prepare_v2(impl_->database, sql, -1, &raw_statement, nullptr) !=
        SQLITE_OK) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "prepare manual peer add"));
    }
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(
        raw_statement, sqlite3_finalize);

    if (sqlite3_bind_int(statement.get(), 1,
                         static_cast<int>(peer.mode)) != SQLITE_OK ||
        sqlite3_bind_int(statement.get(), 2,
                         static_cast<int>(peer.family)) != SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 3, peer.address.c_str(),
                          static_cast<int>(peer.address.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 4, peer.name.c_str(),
                          static_cast<int>(peer.name.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "bind manual peer"));
    }

    if (sqlite3_step(statement.get()) != SQLITE_DONE) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "save manual peer"));
    }
    return sqlite3_last_insert_rowid(impl_->database);
}

std::expected<void, std::string> ManualPeerStore::Remove(std::int64_t id) {
    auto opened = impl_->EnsureOpen();
    if (!opened) {
        return std::unexpected(opened.error());
    }

    constexpr const char* sql = "DELETE FROM manual_peers WHERE id = ?;";
    sqlite3_stmt* raw_statement = nullptr;
    if (sqlite3_prepare_v2(impl_->database, sql, -1, &raw_statement, nullptr) !=
        SQLITE_OK) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "prepare manual peer remove"));
    }
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(
        raw_statement, sqlite3_finalize);
    if (sqlite3_bind_int64(statement.get(), 1, id) != SQLITE_OK) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "bind manual peer remove"));
    }
    if (sqlite3_step(statement.get()) != SQLITE_DONE) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "remove manual peer"));
    }
    return {};
}

}  // namespace backage::client
