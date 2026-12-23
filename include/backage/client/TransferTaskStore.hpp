#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace backage::client {

enum class TransferTaskType : std::uint8_t {
    FileSend = 0,
    FileReceive = 1,
    DirectorySend = 2,
    DirectoryReceive = 3,
};

enum class TransferTaskStatus : std::uint8_t {
    Unknown = 0,
    Pending = 1,
    Success = 2,
    Failed = 3,
};

enum class TransferTaskInitiator : std::uint8_t {
    Local = 0,
    Remote = 1,
};

struct TransferTask {
    std::int64_t id{};
    TransferTaskType type{TransferTaskType::FileSend};
    TransferTaskStatus status{TransferTaskStatus::Unknown};
    TransferTaskInitiator initiator{TransferTaskInitiator::Local};
    std::string peer_id;
    std::string peer_name;
    std::filesystem::path local_path;
    std::string note;
    std::string created_at;
    std::string updated_at;
};

[[nodiscard]] constexpr std::uint8_t ToStorage(TransferTaskType value) noexcept {
    return static_cast<std::uint8_t>(value);
}

[[nodiscard]] constexpr std::uint8_t
ToStorage(TransferTaskStatus value) noexcept {
    return static_cast<std::uint8_t>(value);
}

[[nodiscard]] constexpr std::uint8_t
ToStorage(TransferTaskInitiator value) noexcept {
    return static_cast<std::uint8_t>(value);
}

[[nodiscard]] TransferTaskType ToTransferTaskType(std::uint8_t value) noexcept;
[[nodiscard]] TransferTaskStatus
ToTransferTaskStatus(std::uint8_t value) noexcept;
[[nodiscard]] TransferTaskInitiator
ToTransferTaskInitiator(std::uint8_t value) noexcept;

class TransferTaskStore {
public:
    explicit TransferTaskStore(std::filesystem::path database_path);
    ~TransferTaskStore();

    TransferTaskStore(TransferTaskStore&&) noexcept;
    TransferTaskStore& operator=(TransferTaskStore&&) noexcept;
    TransferTaskStore(const TransferTaskStore&) = delete;
    TransferTaskStore& operator=(const TransferTaskStore&) = delete;

    [[nodiscard]] std::expected<std::int64_t, std::string>
    Add(TransferTask& task);

    [[nodiscard]] std::expected<void, std::string>
    UpdateStatus(std::int64_t id, TransferTaskStatus status,
                 std::string note = {});

    [[nodiscard]] std::expected<std::vector<TransferTask>, std::string>
    Load();

private:
    struct Impl;

    std::unique_ptr<Impl> impl_;
};

}  // namespace backage::client
