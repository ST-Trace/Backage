#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>

#include "backage/transfer/FileTransfer.hpp"

namespace backage::transfer {

inline constexpr std::uint16_t kDirectoryTransferPort{3903};

enum class DirectoryEntryKind : std::uint8_t {
    Directory = 0,
    File = 1,
};

// A directory transfer is intentionally not a list of independent files.  The
// manifest is the durable description of the whole tree; the receiver stages
// the tree under a .part directory and only publishes it after every entry has
// been validated.
struct DirectoryEntry {
    DirectoryEntryKind kind{DirectoryEntryKind::File};
    std::string relative_path;  // Always slash-separated and relative.
    std::uint64_t size{};
    std::uint64_t modified_unix{};
    std::string hash;  // BLAKE3 for files, empty for directories.
};

struct DirectoryManifest {
    std::string root_name;
    std::uint64_t total_bytes{};
    std::uint64_t file_count{};
    std::uint64_t directory_count{};
    std::vector<DirectoryEntry> entries;
};

struct IncomingDirectory {
    Identity sender;
    std::string name;
    std::uint64_t file_count{};
    std::uint64_t directory_count{};
    std::uint64_t total_bytes{};
};

struct DirectoryReceiveDecision {
    bool accepted{};
    std::filesystem::path destination;
    std::string reason;
};

enum class DirectoryTransferState : std::uint8_t {
    Idle = 0,
    Offering = 1,
    AwaitingConsent = 2,
    SendingManifest = 3,
    AwaitingManifestAck = 4,
    SendingFiles = 5,
    AwaitingComplete = 6,
    Completed = 7,
    Failed = 8,
    Cancelled = 9,
};

struct DirectoryProgress {
    DirectoryTransferState state{DirectoryTransferState::Idle};
    std::string current_relative_path;
    std::uint64_t files_done{};
    std::uint64_t files_total{};
    std::uint64_t bytes_done{};
    std::uint64_t bytes_total{};
};

using DirectoryConsentHandler =
    std::function<DirectoryReceiveDecision(const IncomingDirectory&)>;
using DirectoryProgressHandler =
    std::function<void(const DirectoryProgress&)>;
using DirectoryCompleteHandler = std::function<void(
    const IncomingDirectory&, const std::filesystem::path&, std::string error)>;

[[nodiscard]] std::expected<DirectoryManifest, std::string>
BuildDirectoryManifest(const std::filesystem::path& directory);

struct DirectoryHashReport {
    std::filesystem::path hash_file;
    std::filesystem::path state_file;
    std::string hash;
};

// Writes <folder>_directory_hash.txt next to the selected folder.  That file
// contains a tree with each regular file followed by "-<blake3>".  The state
// file records the completion time and the BLAKE3 of the tree file.
[[nodiscard]] std::expected<DirectoryHashReport, std::string>
WriteDirectoryHashReport(const std::filesystem::path& directory);

class DirectoryTransferServer {
public:
    DirectoryTransferServer();
    ~DirectoryTransferServer();

    DirectoryTransferServer(const DirectoryTransferServer&) = delete;
    DirectoryTransferServer& operator=(const DirectoryTransferServer&) = delete;

    [[nodiscard]] std::expected<void, std::string>
    Start(std::uint16_t port, Identity self, DirectoryConsentHandler consent,
          DirectoryCompleteHandler complete);

    void Stop() noexcept;
    [[nodiscard]] bool IsStopping() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class DirectoryTransferClient {
public:
    [[nodiscard]] static std::expected<void, std::string>
    SendDirectory(const std::string& host, std::uint16_t port, Identity self,
                  const std::filesystem::path& directory,
                  DirectoryProgressHandler progress,
                  std::stop_token stop = {},
                  std::uint32_t interface_index = 0);
};

}  // namespace backage::transfer
