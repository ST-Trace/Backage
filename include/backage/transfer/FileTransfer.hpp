#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>

namespace backage::transfer {

inline constexpr std::uint16_t kFileTransferPort{3902};
inline constexpr std::uint64_t kChunkSize{64U * 1024U};
inline constexpr std::chrono::milliseconds kConnectTimeout{10000};
inline constexpr std::chrono::milliseconds kIoTimeout{30000};

struct Identity {
    std::string node_id;
    std::string name;
    std::string ip;
    std::string platform;
};

struct IncomingFile {
    Identity sender;
    std::string name;
    std::uint64_t size{};
};

struct ReceiveDecision {
    bool accepted{};
    std::filesystem::path destination;
    std::string reason;
};

struct Progress {
    std::uint64_t transferred{};
    std::uint64_t total{};
};

struct LocalFileInfo {
    std::uint64_t size{};
    std::string hash;
};

using ConsentHandler = std::function<ReceiveDecision(const IncomingFile&)>;
using ProgressHandler = std::function<void(const Progress&)>;
using CompleteHandler = std::function<void(
    const IncomingFile&, const std::filesystem::path&, std::string hash,
    std::string error)>;

class FileTransferServer {
public:
    FileTransferServer();
    ~FileTransferServer();

    FileTransferServer(const FileTransferServer&) = delete;
    FileTransferServer& operator=(const FileTransferServer&) = delete;

    [[nodiscard]] std::expected<void, std::string>
    Start(std::uint16_t port, Identity self, ConsentHandler consent,
          CompleteHandler complete);

    void Stop() noexcept;
    [[nodiscard]] bool IsStopping() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class FileTransferClient {
public:
    [[nodiscard]] static std::expected<LocalFileInfo, std::string>
    ComputeFileInfo(const std::filesystem::path& file);

    [[nodiscard]] static std::expected<void, std::string>
    WriteLocalInfo(const std::filesystem::path& file);

    [[nodiscard]] static std::expected<void, std::string>
    SendFile(const std::string& host, std::uint16_t port, Identity self,
             const std::filesystem::path& file, ProgressHandler progress,
             std::stop_token stop = {}, std::uint32_t interface_index = 0);
};

}  // namespace backage::transfer
