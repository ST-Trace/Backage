#include "backage/client/TransferTaskStore.hpp"

#include <sqlite3.h>

#include <chrono>
#include <ctime>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <utility>

#include "SettingsSchema.hpp"

namespace backage::client {
namespace {

std::string NowUtc() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &time);
#else
    gmtime_r(&time, &tm);
#endif
    std::ostringstream stream;
    stream << std::put_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
    return stream.str();
}

}  // namespace

TransferTaskType ToTransferTaskType(std::uint8_t value) noexcept {
    switch (value) {
        case 1:
            return TransferTaskType::FileReceive;
        case 2:
            return TransferTaskType::DirectorySend;
        case 3:
            return TransferTaskType::DirectoryReceive;
        default:
            return TransferTaskType::FileSend;
    }
}

TransferTaskStatus ToTransferTaskStatus(std::uint8_t value) noexcept {
    switch (value) {
        case 1:
            return TransferTaskStatus::Pending;
        case 2:
            return TransferTaskStatus::Success;
        case 3:
            return TransferTaskStatus::Failed;
        default:
            return TransferTaskStatus::Unknown;
    }
}

TransferTaskInitiator ToTransferTaskInitiator(std::uint8_t value) noexcept {
    return value == 1 ? TransferTaskInitiator::Remote
                      : TransferTaskInitiator::Local;
}

struct TransferTaskStore::Impl {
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
            "CREATE TABLE IF NOT EXISTS transfer_tasks ("
            "  id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "  type INTEGER NOT NULL,"
            "  status INTEGER NOT NULL,"
            "  initiator INTEGER NOT NULL,"
            "  peer_id TEXT NOT NULL DEFAULT '',"
            "  peer_name TEXT NOT NULL DEFAULT '',"
            "  local_path TEXT NOT NULL DEFAULT '',"
            "  note TEXT NOT NULL DEFAULT '',"
            "  created_at TEXT NOT NULL,"
            "  updated_at TEXT NOT NULL"
            ");"
            "CREATE INDEX IF NOT EXISTS transfer_tasks_status "
            "ON transfer_tasks(status);";
        char* error_message = nullptr;
        if (sqlite3_exec(database, schema, nullptr, nullptr, &error_message) !=
            SQLITE_OK) {
            std::string message = error_message != nullptr
                                      ? error_message
                                      : "transfer task schema failed";
            sqlite3_free(error_message);
            sqlite3_close(database);
            database = nullptr;
            return std::unexpected("create transfer task table: " + message);
        }
        return {};
    }

    std::filesystem::path database_path;
    sqlite3* database{nullptr};
};

TransferTaskStore::TransferTaskStore(std::filesystem::path database_path)
    : impl_(std::make_unique<Impl>(std::move(database_path))) {}

TransferTaskStore::~TransferTaskStore() = default;

TransferTaskStore::TransferTaskStore(TransferTaskStore&&) noexcept = default;

TransferTaskStore& TransferTaskStore::operator=(TransferTaskStore&&) noexcept =
    default;

std::expected<std::int64_t, std::string>
TransferTaskStore::Add(TransferTask& task) {
    auto opened = impl_->EnsureOpen();
    if (!opened) {
        return std::unexpected(opened.error());
    }

    if (task.created_at.empty()) {
        task.created_at = NowUtc();
    }
    if (task.updated_at.empty()) {
        task.updated_at = task.created_at;
    }

    constexpr const char* sql =
        "INSERT INTO transfer_tasks "
        "(type, status, initiator, peer_id, peer_name, local_path, note, "
        " created_at, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?);";
    sqlite3_stmt* raw_statement = nullptr;
    if (sqlite3_prepare_v2(impl_->database, sql, -1, &raw_statement, nullptr) !=
        SQLITE_OK) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "prepare transfer task add"));
    }
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(
        raw_statement, sqlite3_finalize);

    const auto path = task.local_path.string();
    if (sqlite3_bind_int(statement.get(), 1, ToStorage(task.type)) !=
            SQLITE_OK ||
        sqlite3_bind_int(statement.get(), 2, ToStorage(task.status)) !=
            SQLITE_OK ||
        sqlite3_bind_int(statement.get(), 3, ToStorage(task.initiator)) !=
            SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 4, task.peer_id.c_str(),
                          static_cast<int>(task.peer_id.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 5, task.peer_name.c_str(),
                          static_cast<int>(task.peer_name.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 6, path.c_str(),
                          static_cast<int>(path.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 7, task.note.c_str(),
                          static_cast<int>(task.note.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 8, task.created_at.c_str(),
                          static_cast<int>(task.created_at.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 9, task.updated_at.c_str(),
                          static_cast<int>(task.updated_at.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "bind transfer task"));
    }
    if (sqlite3_step(statement.get()) != SQLITE_DONE) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "save transfer task"));
    }
    task.id = sqlite3_last_insert_rowid(impl_->database);
    return task.id;
}

std::expected<void, std::string>
TransferTaskStore::UpdateStatus(std::int64_t id, TransferTaskStatus status,
                                std::string note) {
    auto opened = impl_->EnsureOpen();
    if (!opened) {
        return std::unexpected(opened.error());
    }

    constexpr const char* sql =
        "UPDATE transfer_tasks SET status = ?, note = ?, updated_at = ? "
        "WHERE id = ?;";
    sqlite3_stmt* raw_statement = nullptr;
    if (sqlite3_prepare_v2(impl_->database, sql, -1, &raw_statement, nullptr) !=
        SQLITE_OK) {
        return std::unexpected(detail::SqliteError(
            impl_->database, "prepare transfer task update"));
    }
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(
        raw_statement, sqlite3_finalize);

    const auto updated_at = NowUtc();
    if (sqlite3_bind_int(statement.get(), 1, ToStorage(status)) != SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 2, note.c_str(),
                          static_cast<int>(note.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_text(statement.get(), 3, updated_at.c_str(),
                          static_cast<int>(updated_at.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_int64(statement.get(), 4, id) != SQLITE_OK) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "bind transfer task update"));
    }
    if (sqlite3_step(statement.get()) != SQLITE_DONE) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "update transfer task"));
    }
    return {};
}

std::expected<std::vector<TransferTask>, std::string>
TransferTaskStore::Load() {
    auto opened = impl_->EnsureOpen();
    if (!opened) {
        return std::unexpected(opened.error());
    }

    constexpr const char* sql =
        "SELECT id, type, status, initiator, peer_id, peer_name, local_path, "
        "note, created_at, updated_at FROM transfer_tasks "
        "ORDER BY id DESC;";
    sqlite3_stmt* raw_statement = nullptr;
    if (sqlite3_prepare_v2(impl_->database, sql, -1, &raw_statement, nullptr) !=
        SQLITE_OK) {
        return std::unexpected(detail::SqliteError(
            impl_->database, "prepare transfer task load"));
    }
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(
        raw_statement, sqlite3_finalize);

    std::vector<TransferTask> tasks;
    int step = SQLITE_ROW;
    while ((step = sqlite3_step(statement.get())) == SQLITE_ROW) {
        TransferTask task;
        task.id = sqlite3_column_int64(statement.get(), 0);
        task.type = ToTransferTaskType(
            static_cast<std::uint8_t>(sqlite3_column_int(statement.get(), 1)));
        task.status = ToTransferTaskStatus(
            static_cast<std::uint8_t>(sqlite3_column_int(statement.get(), 2)));
        task.initiator = ToTransferTaskInitiator(
            static_cast<std::uint8_t>(sqlite3_column_int(statement.get(), 3)));
        task.peer_id = reinterpret_cast<const char*>(
            sqlite3_column_text(statement.get(), 4) != nullptr
                ? sqlite3_column_text(statement.get(), 4)
                : reinterpret_cast<const unsigned char*>(""));
        task.peer_name = reinterpret_cast<const char*>(
            sqlite3_column_text(statement.get(), 5) != nullptr
                ? sqlite3_column_text(statement.get(), 5)
                : reinterpret_cast<const unsigned char*>(""));
        task.local_path = reinterpret_cast<const char*>(
            sqlite3_column_text(statement.get(), 6) != nullptr
                ? sqlite3_column_text(statement.get(), 6)
                : reinterpret_cast<const unsigned char*>(""));
        task.note = reinterpret_cast<const char*>(
            sqlite3_column_text(statement.get(), 7) != nullptr
                ? sqlite3_column_text(statement.get(), 7)
                : reinterpret_cast<const unsigned char*>(""));
        task.created_at = reinterpret_cast<const char*>(
            sqlite3_column_text(statement.get(), 8) != nullptr
                ? sqlite3_column_text(statement.get(), 8)
                : reinterpret_cast<const unsigned char*>(""));
        task.updated_at = reinterpret_cast<const char*>(
            sqlite3_column_text(statement.get(), 9) != nullptr
                ? sqlite3_column_text(statement.get(), 9)
                : reinterpret_cast<const unsigned char*>(""));
        tasks.push_back(std::move(task));
    }
    if (step != SQLITE_DONE) {
        return std::unexpected(
            detail::SqliteError(impl_->database, "read transfer tasks"));
    }
    return tasks;
}

}  // namespace backage::client
