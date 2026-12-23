#include "backage/transfer/DirectoryTransfer.hpp"

#include <asio.hpp>
#include <asio/awaitable.hpp>
#include <asio/co_spawn.hpp>
#include <asio/detached.hpp>
#include <asio/experimental/awaitable_operators.hpp>
#include <asio/use_awaitable.hpp>
#include <blake3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <fstream>
#include <format>
#include <iomanip>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "backage/Log.hpp"
#include "backage/protocol/BackgeType.hpp"
#include "backage/protocol/Message.hpp"

namespace backage::transfer {
namespace {

using asio::ip::tcp;
using protocol::BackgeType;
using protocol::BackageHeader;
using protocol::BackageMessage;
using namespace asio::experimental::awaitable_operators;

constexpr std::size_t kDirectoryChunkSize = 64U * 1024U;
constexpr std::size_t kMaxActiveConnections = 4;

std::filesystem::path PathFromUtf8(std::string_view value) {
    return std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(value.data()), value.size()));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const auto value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()),
                       value.size());
}

std::string PathToGenericUtf8(const std::filesystem::path& path) {
    const auto value = path.generic_u8string();
    return std::string(reinterpret_cast<const char*>(value.data()),
                       value.size());
}

struct Frame {
    BackageHeader header{};
    std::vector<std::byte> payload;
};

struct DirectoryHello {
    std::uint32_t version{1};
    std::uint64_t connection_id{};
    std::string node_id;
    std::string name;
    std::string ip;
    std::string platform;
};

struct DirectoryOffer {
    std::uint64_t transfer_id{};
    std::string root_name;
    std::uint64_t directory_count{};
    std::uint64_t file_count{};
    std::uint64_t total_bytes{};
};

struct DirectoryAccept {
    std::uint64_t transfer_id{};
    bool accepted{};
    std::string reason;
};

struct DirectoryEntryMeta {
    std::uint64_t transfer_id{};
    std::uint32_t kind{};
    std::string relative_path;
    std::uint64_t size{};
    std::uint64_t modified_unix{};
    std::string hash;
};

struct DirectoryManifestEnd {
    std::uint64_t transfer_id{};
    std::uint64_t directory_count{};
    std::uint64_t file_count{};
    std::uint64_t total_bytes{};
};

struct DirectoryManifestAck {
    std::uint64_t transfer_id{};
    bool accepted{};
    std::string reason;
};

struct DirectoryFileBegin {
    std::uint64_t transfer_id{};
    std::string relative_path;
    std::uint64_t size{};
    std::string hash;
};

struct DirectoryFileAck {
    std::uint64_t transfer_id{};
    std::string relative_path;
    bool accepted{};
    std::string reason;
};

struct DirectoryEnd {
    std::uint64_t transfer_id{};
    std::uint64_t directory_count{};
    std::uint64_t file_count{};
    std::uint64_t total_bytes{};
};

struct DirectoryComplete {
    std::uint64_t transfer_id{};
    bool accepted{};
    std::string reason;
};

void PutU32(std::vector<std::byte>& out, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xFFU));
    }
}

void PutU64(std::vector<std::byte>& out, std::uint64_t value) {
    for (int shift = 0; shift < 64; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xFFU));
    }
}

void PutBool(std::vector<std::byte>& out, bool value) {
    out.push_back(static_cast<std::byte>(value ? 1 : 0));
}

void PutString(std::vector<std::byte>& out, const std::string& value) {
    PutU32(out, static_cast<std::uint32_t>(value.size()));
    const auto* bytes = reinterpret_cast<const std::byte*>(value.data());
    out.insert(out.end(), bytes, bytes + value.size());
}

bool GetU32(const std::vector<std::byte>& data, std::size_t& offset,
            std::uint32_t& value) {
    if (offset + 4 > data.size()) {
        return false;
    }
    value = 0;
    for (int i = 0; i < 4; ++i) {
        value |= static_cast<std::uint32_t>(data[offset + i]) << (i * 8);
    }
    offset += 4;
    return true;
}

bool GetU64(const std::vector<std::byte>& data, std::size_t& offset,
            std::uint64_t& value) {
    if (offset + 8 > data.size()) {
        return false;
    }
    value = 0;
    for (int i = 0; i < 8; ++i) {
        value |= static_cast<std::uint64_t>(data[offset + i]) << (i * 8);
    }
    offset += 8;
    return true;
}

bool GetBool(const std::vector<std::byte>& data, std::size_t& offset,
             bool& value) {
    if (offset >= data.size()) {
        return false;
    }
    value = data[offset++] != std::byte{0};
    return true;
}

bool GetString(const std::vector<std::byte>& data, std::size_t& offset,
               std::string& value) {
    std::uint32_t size = 0;
    if (!GetU32(data, offset, size) || offset + size > data.size()) {
        return false;
    }
    value.assign(reinterpret_cast<const char*>(data.data() + offset), size);
    offset += size;
    return true;
}

std::vector<std::byte> EncodeHello(const DirectoryHello& hello) {
    std::vector<std::byte> out;
    PutU32(out, hello.version);
    PutU64(out, hello.connection_id);
    PutString(out, hello.node_id);
    PutString(out, hello.name);
    PutString(out, hello.ip);
    PutString(out, hello.platform);
    return out;
}

bool DecodeHello(const std::vector<std::byte>& data, DirectoryHello& value) {
    std::size_t offset = 0;
    return GetU32(data, offset, value.version) &&
           GetU64(data, offset, value.connection_id) &&
           GetString(data, offset, value.node_id) &&
           GetString(data, offset, value.name) &&
           GetString(data, offset, value.ip) &&
           GetString(data, offset, value.platform) &&
           offset == data.size();
}

std::vector<std::byte> EncodeOffer(const DirectoryOffer& value) {
    std::vector<std::byte> out;
    PutU64(out, value.transfer_id);
    PutString(out, value.root_name);
    PutU64(out, value.directory_count);
    PutU64(out, value.file_count);
    PutU64(out, value.total_bytes);
    return out;
}

bool DecodeOffer(const std::vector<std::byte>& data, DirectoryOffer& value) {
    std::size_t offset = 0;
    return GetU64(data, offset, value.transfer_id) &&
           GetString(data, offset, value.root_name) &&
           GetU64(data, offset, value.directory_count) &&
           GetU64(data, offset, value.file_count) &&
           GetU64(data, offset, value.total_bytes) &&
           offset == data.size();
}

std::vector<std::byte> EncodeAccept(const DirectoryAccept& value) {
    std::vector<std::byte> out;
    PutU64(out, value.transfer_id);
    PutBool(out, value.accepted);
    PutString(out, value.reason);
    return out;
}

bool DecodeAccept(const std::vector<std::byte>& data, DirectoryAccept& value) {
    std::size_t offset = 0;
    return GetU64(data, offset, value.transfer_id) &&
           GetBool(data, offset, value.accepted) &&
           GetString(data, offset, value.reason) &&
           offset == data.size();
}

std::vector<std::byte> EncodeEntry(const DirectoryEntryMeta& value) {
    std::vector<std::byte> out;
    PutU64(out, value.transfer_id);
    PutU32(out, value.kind);
    PutString(out, value.relative_path);
    PutU64(out, value.size);
    PutU64(out, value.modified_unix);
    PutString(out, value.hash);
    return out;
}

bool DecodeEntry(const std::vector<std::byte>& data,
                 DirectoryEntryMeta& value) {
    std::size_t offset = 0;
    return GetU64(data, offset, value.transfer_id) &&
           GetU32(data, offset, value.kind) &&
           GetString(data, offset, value.relative_path) &&
           GetU64(data, offset, value.size) &&
           GetU64(data, offset, value.modified_unix) &&
           GetString(data, offset, value.hash) &&
           offset == data.size();
}

std::vector<std::byte> EncodeManifestEnd(const DirectoryManifestEnd& value) {
    std::vector<std::byte> out;
    PutU64(out, value.transfer_id);
    PutU64(out, value.directory_count);
    PutU64(out, value.file_count);
    PutU64(out, value.total_bytes);
    return out;
}

bool DecodeManifestEnd(const std::vector<std::byte>& data,
                       DirectoryManifestEnd& value) {
    std::size_t offset = 0;
    return GetU64(data, offset, value.transfer_id) &&
           GetU64(data, offset, value.directory_count) &&
           GetU64(data, offset, value.file_count) &&
           GetU64(data, offset, value.total_bytes) &&
           offset == data.size();
}

std::vector<std::byte> EncodeManifestAck(const DirectoryManifestAck& value) {
    std::vector<std::byte> out;
    PutU64(out, value.transfer_id);
    PutBool(out, value.accepted);
    PutString(out, value.reason);
    return out;
}

bool DecodeManifestAck(const std::vector<std::byte>& data,
                       DirectoryManifestAck& value) {
    std::size_t offset = 0;
    return GetU64(data, offset, value.transfer_id) &&
           GetBool(data, offset, value.accepted) &&
           GetString(data, offset, value.reason) &&
           offset == data.size();
}

std::vector<std::byte> EncodeFileBegin(const DirectoryFileBegin& value) {
    std::vector<std::byte> out;
    PutU64(out, value.transfer_id);
    PutString(out, value.relative_path);
    PutU64(out, value.size);
    PutString(out, value.hash);
    return out;
}

bool DecodeFileBegin(const std::vector<std::byte>& data,
                     DirectoryFileBegin& value) {
    std::size_t offset = 0;
    return GetU64(data, offset, value.transfer_id) &&
           GetString(data, offset, value.relative_path) &&
           GetU64(data, offset, value.size) &&
           GetString(data, offset, value.hash) &&
           offset == data.size();
}

std::vector<std::byte> EncodeFileAck(const DirectoryFileAck& value) {
    std::vector<std::byte> out;
    PutU64(out, value.transfer_id);
    PutString(out, value.relative_path);
    PutBool(out, value.accepted);
    PutString(out, value.reason);
    return out;
}

bool DecodeFileAck(const std::vector<std::byte>& data,
                   DirectoryFileAck& value) {
    std::size_t offset = 0;
    return GetU64(data, offset, value.transfer_id) &&
           GetString(data, offset, value.relative_path) &&
           GetBool(data, offset, value.accepted) &&
           GetString(data, offset, value.reason) &&
           offset == data.size();
}

std::vector<std::byte> EncodeEnd(const DirectoryEnd& value) {
    std::vector<std::byte> out;
    PutU64(out, value.transfer_id);
    PutU64(out, value.directory_count);
    PutU64(out, value.file_count);
    PutU64(out, value.total_bytes);
    return out;
}

bool DecodeEnd(const std::vector<std::byte>& data, DirectoryEnd& value) {
    std::size_t offset = 0;
    return GetU64(data, offset, value.transfer_id) &&
           GetU64(data, offset, value.directory_count) &&
           GetU64(data, offset, value.file_count) &&
           GetU64(data, offset, value.total_bytes) &&
           offset == data.size();
}

std::vector<std::byte> EncodeComplete(const DirectoryComplete& value) {
    std::vector<std::byte> out;
    PutU64(out, value.transfer_id);
    PutBool(out, value.accepted);
    PutString(out, value.reason);
    return out;
}

bool DecodeComplete(const std::vector<std::byte>& data,
                    DirectoryComplete& value) {
    std::size_t offset = 0;
    return GetU64(data, offset, value.transfer_id) &&
           GetBool(data, offset, value.accepted) &&
           GetString(data, offset, value.reason) &&
           offset == data.size();
}

std::uint32_t ReadU32(const std::vector<std::byte>& data,
                      std::size_t offset) {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
        value |= static_cast<std::uint32_t>(data[offset + i]) << (i * 8);
    }
    return value;
}

std::uint64_t ReadU64(const std::vector<std::byte>& data,
                      std::size_t offset) {
    std::uint64_t value = 0;
    for (int i = 0; i < 8; ++i) {
        value |= static_cast<std::uint64_t>(data[offset + i]) << (i * 8);
    }
    return value;
}

std::uint64_t NextTransferId();

std::string Hex(const std::array<std::uint8_t, BLAKE3_OUT_LEN>& digest) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(digest.size() * 2);
    for (const auto byte : digest) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 0x0FU]);
    }
    return result;
}

std::string HashFile(const std::filesystem::path& path, std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "cannot open file for hashing";
        return {};
    }
    blake3_hasher hasher;
    blake3_hasher_init(&hasher);
    std::array<char, kDirectoryChunkSize> buffer{};
    while (input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto read = input.gcount();
        if (read > 0) {
            blake3_hasher_update(&hasher, buffer.data(),
                                 static_cast<std::size_t>(read));
        }
    }
    if (!input.eof()) {
        error = "read error while hashing";
        return {};
    }
    std::array<std::uint8_t, BLAKE3_OUT_LEN> digest{};
    blake3_hasher_finalize(&hasher, digest.data(), digest.size());
    return Hex(digest);
}

std::string RemoteIp(const std::string& endpoint) {
    const auto colon = endpoint.rfind(':');
    return colon == std::string::npos ? endpoint : endpoint.substr(0, colon);
}

Identity IdentityFromHello(const DirectoryHello& hello, std::string remote) {
    Identity identity;
    identity.node_id = hello.node_id;
    identity.name = hello.name;
    identity.ip = hello.ip.empty() ? std::move(remote) : hello.ip;
    identity.platform = hello.platform;
    return identity;
}

DirectoryHello HelloFromIdentity(const Identity& identity) {
    DirectoryHello hello;
    hello.connection_id = NextTransferId();
    hello.node_id = identity.node_id;
    hello.name = identity.name;
    hello.ip = identity.ip;
    hello.platform = identity.platform;
    return hello;
}

std::uint64_t NextTransferId() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now).count());
}

std::filesystem::path SafeRootName(const std::string& name) {
    const std::filesystem::path candidate = PathFromUtf8(name);
    auto filename = candidate.filename();
    if (filename.empty() || filename == "." || filename == "..") {
        return "received_directory";
    }
    return filename;
}

bool SafeRelativePath(const std::string& value,
                      std::filesystem::path& relative) {
    if (value.empty()) {
        return false;
    }
    relative = PathFromUtf8(value);
    if (relative.is_absolute()) {
        return false;
    }
    for (const auto& part : relative) {
        if (part == "..") {
            return false;
        }
    }
    return !relative.empty();
}

std::filesystem::path UniquePath(const std::filesystem::path& directory,
                                 const std::filesystem::path& filename) {
    auto candidate = directory / filename;
    if (!std::filesystem::exists(candidate)) {
        return candidate;
    }
    const auto stem = PathToUtf8(filename.stem());
    const auto extension = PathToUtf8(filename.extension());
    for (int index = 1; index < 10000; ++index) {
        candidate =
            directory / (stem + " (" + std::to_string(index) + ")" + extension);
        if (!std::filesystem::exists(candidate)) {
            return candidate;
        }
    }
    return directory / (stem + "-received" + extension);
}

struct TreeNode {
    std::string name;
    bool directory{};
    std::string hash;
    std::map<std::string, TreeNode> children;
};

void RenderTree(const TreeNode& node, std::ostream& output,
                const std::string& prefix, bool last, bool root) {
    if (root) {
        output << node.name << "/\n";
    } else {
        output << prefix << (last ? "└── " : "├── ") << node.name;
        if (node.directory) {
            output << "/";
        } else {
            output << "-" << node.hash;
        }
        output << "\n";
    }

    std::vector<const TreeNode*> children;
    children.reserve(node.children.size());
    for (const auto& [name, child] : node.children) {
        (void)name;
        children.push_back(&child);
    }
    std::sort(children.begin(), children.end(),
              [](const TreeNode* left, const TreeNode* right) {
                  if (left->directory != right->directory) {
                      return left->directory;
                  }
                  return left->name < right->name;
              });

    const auto child_prefix =
        root ? std::string{} : prefix + (last ? "    " : "│   ");
    for (std::size_t index = 0; index < children.size(); ++index) {
        RenderTree(*children[index], output, child_prefix,
                   index + 1 == children.size(), false);
    }
}

std::string NowLocalText() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &time);
#else
    localtime_r(&time, &tm);
#endif
    std::ostringstream stream;
    stream << std::put_time(&tm, "%Y-%m-%dT%H:%M:%S");
    return stream.str();
}

template <typename T>
asio::awaitable<T> WithTimeout(tcp::socket& socket, asio::awaitable<T> op,
                              std::chrono::milliseconds timeout) {
    asio::steady_timer timer(socket.get_executor());
    timer.expires_after(timeout);
    auto result = co_await (std::move(op) ||
                            timer.async_wait(asio::use_awaitable));
    if (result.index() == 1) {
        asio::error_code ignored;
        socket.close(ignored);
        throw asio::system_error(asio::error::timed_out);
    }
    timer.cancel();
    if constexpr (std::is_void_v<T>) {
        co_return;
    } else {
        co_return std::get<0>(std::move(result));
    }
}

asio::awaitable<std::vector<std::byte>>
ReadExactAsync(tcp::socket& socket, std::size_t size) {
    std::vector<std::byte> out(size);
    std::size_t received = 0;
    while (received < size) {
        const auto chunk = co_await WithTimeout(
            socket,
            socket.async_read_some(
                asio::buffer(out.data() + received, size - received),
                asio::use_awaitable),
            kIoTimeout);
        if (chunk == 0) {
            throw asio::system_error(asio::error::eof);
        }
        received += chunk;
    }
    co_return out;
}

asio::awaitable<Frame> ReadFrameAsync(tcp::socket& socket) {
    auto header_bytes = co_await ReadExactAsync(socket, protocol::kHeaderSize);
    const auto header = protocol::DecodeHeader(header_bytes);
    if (!header || header->Length > protocol::kMaxPayloadSize) {
        throw asio::system_error(asio::error::invalid_argument);
    }
    Frame frame;
    frame.header = *header;
    if (header->Length != 0) {
        frame.payload = co_await ReadExactAsync(
            socket, static_cast<std::size_t>(header->Length));
    }
    co_return frame;
}

asio::awaitable<void> SendFrameAsync(tcp::socket& socket, BackgeType type,
                                     const std::vector<std::byte>& payload) {
    BackageMessage message;
    message.Header.Type = static_cast<std::uint32_t>(type);
    message.Header.Length = payload.size();
    message.Payload = payload;
    const auto encoded = protocol::Encode(message);
    if (!encoded) {
        throw asio::system_error(asio::error::invalid_argument);
    }
    co_await WithTimeout(
        socket,
        asio::async_write(socket, asio::buffer(*encoded),
                          asio::use_awaitable),
        kIoTimeout);
}

}  // namespace

std::expected<DirectoryManifest, std::string>
BuildDirectoryManifest(const std::filesystem::path& directory) {
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error)) {
        return std::unexpected("not a directory: " + PathToUtf8(directory));
    }

    DirectoryManifest manifest;
    manifest.root_name =
        PathToUtf8(SafeRootName(PathToUtf8(directory.filename())));
    std::filesystem::recursive_directory_iterator iterator(
        directory, std::filesystem::directory_options::skip_permission_denied,
        error);
    if (error) {
        return std::unexpected("cannot enumerate directory: " + error.message());
    }
    const std::filesystem::recursive_directory_iterator end;
    for (; iterator != end; iterator.increment(error)) {
        if (error) {
            return std::unexpected("directory enumeration: " + error.message());
        }
        const auto& absolute = iterator->path();
        const auto relative = absolute.lexically_relative(directory);
        if (relative.empty()) {
            continue;
        }
        const auto status = iterator->symlink_status(error);
        if (error) {
            return std::unexpected("cannot stat: " + PathToUtf8(absolute));
        }
        if (std::filesystem::is_symlink(status)) {
            continue;
        }
        DirectoryEntry entry;
        entry.relative_path = PathToGenericUtf8(relative);
        if (std::filesystem::is_directory(status)) {
            entry.kind = DirectoryEntryKind::Directory;
            ++manifest.directory_count;
            manifest.entries.push_back(std::move(entry));
            continue;
        }
        if (!std::filesystem::is_regular_file(status)) {
            continue;
        }
        entry.kind = DirectoryEntryKind::File;
        const auto size = std::filesystem::file_size(absolute, error);
        if (error) {
            return std::unexpected("cannot read file size: " +
                                   PathToUtf8(absolute));
        }
        entry.size = size;
        std::string hash_error;
        entry.hash = HashFile(absolute, hash_error);
        if (entry.hash.empty()) {
            return std::unexpected("cannot hash " + PathToUtf8(absolute) + ": " +
                                   hash_error);
        }
        ++manifest.file_count;
        manifest.total_bytes += entry.size;
        manifest.entries.push_back(std::move(entry));
    }
    std::sort(manifest.entries.begin(), manifest.entries.end(),
              [](const DirectoryEntry& left, const DirectoryEntry& right) {
                  return left.relative_path < right.relative_path;
              });
    return manifest;
}

std::expected<DirectoryHashReport, std::string>
WriteDirectoryHashReport(const std::filesystem::path& directory) {
    auto manifest = BuildDirectoryManifest(directory);
    if (!manifest) {
        return std::unexpected(manifest.error());
    }

    TreeNode root;
    root.name = manifest->root_name;
    root.directory = true;
    for (const auto& entry : manifest->entries) {
        std::vector<std::string> parts;
        std::string_view remaining(entry.relative_path);
        while (!remaining.empty()) {
            const auto slash = remaining.find('/');
            if (slash == std::string_view::npos) {
                parts.emplace_back(remaining);
                break;
            }
            parts.emplace_back(remaining.substr(0, slash));
            remaining.remove_prefix(slash + 1);
        }
        if (parts.empty()) {
            continue;
        }
        TreeNode* current = &root;
        for (std::size_t index = 0; index < parts.size(); ++index) {
            const bool last = index + 1 == parts.size();
            auto [iterator, inserted] =
                current->children.try_emplace(parts[index]);
            if (inserted) {
                iterator->second.name = parts[index];
                iterator->second.directory =
                    !last || entry.kind == DirectoryEntryKind::Directory;
            }
            if (last) {
                iterator->second.directory =
                    entry.kind == DirectoryEntryKind::Directory;
                iterator->second.hash = entry.hash;
            }
            current = &iterator->second;
        }
    }

    std::error_code error;
    auto parent = directory.parent_path();
    if (parent.empty()) {
        parent = std::filesystem::current_path(error);
    }
    if (error) {
        return std::unexpected("cannot resolve output directory");
    }
    const auto base_name = PathToUtf8(directory.filename()).empty()
                               ? std::string{"directory"}
                               : PathToUtf8(directory.filename());
    const auto hash_path =
        parent / PathFromUtf8(base_name + "_directory_hash.txt");
    const auto state_path =
        parent / PathFromUtf8(base_name + "_directory_state.txt");

    std::ostringstream tree;
    RenderTree(root, tree, {}, true, true);
    std::ofstream hash_output(hash_path, std::ios::binary | std::ios::trunc);
    if (!hash_output) {
        return std::unexpected("cannot write " + PathToUtf8(hash_path));
    }
    hash_output << tree.str();
    hash_output.close();
    if (!hash_output) {
        return std::unexpected("cannot write " + PathToUtf8(hash_path));
    }

    auto hash_info = FileTransferClient::ComputeFileInfo(hash_path);
    if (!hash_info) {
        return std::unexpected(hash_info.error());
    }

    std::ofstream state_output(state_path, std::ios::binary | std::ios::trunc);
    if (!state_output) {
        return std::unexpected("cannot write " + PathToUtf8(state_path));
    }
    state_output << "completed_at: " << NowLocalText() << "\n"
                 << "directory_hash_file: "
                 << PathToUtf8(hash_path.filename()) << "\n"
                 << "hash: " << hash_info->hash << "\n";
    state_output.close();
    if (!state_output) {
        return std::unexpected("cannot write " + PathToUtf8(state_path));
    }

    return DirectoryHashReport{hash_path, state_path, hash_info->hash};
}

struct DirectoryTransferServer::Impl {
    ~Impl() { Stop(); }

    std::expected<void, std::string>
    Start(std::uint16_t port, Identity identity,
          DirectoryConsentHandler consent, DirectoryCompleteHandler complete) {
        Stop();
        stopping.store(false, std::memory_order_release);
        self = std::move(identity);
        consent_handler = std::move(consent);
        complete_handler = std::move(complete);

        io = std::make_unique<asio::io_context>();
        inv4 = std::make_unique<tcp::acceptor>(*io);
        inv6 = std::make_unique<tcp::acceptor>(*io);
        const auto open_listener = [](tcp::acceptor& acceptor,
                                      const tcp::endpoint& endpoint,
                                      bool v6_only) -> asio::error_code {
            asio::error_code error;
            acceptor.open(endpoint.protocol(), error);
            if (error) {
                return error;
            }
            if (endpoint.address().is_v6()) {
                acceptor.set_option(asio::ip::v6_only(v6_only), error);
                if (error) {
                    return error;
                }
            }
            acceptor.set_option(tcp::acceptor::reuse_address(true), error);
            if (error) {
                return error;
            }
            acceptor.bind(endpoint, error);
            if (error) {
                return error;
            }
            acceptor.listen(asio::socket_base::max_listen_connections, error);
            return error;
        };

        const auto v4_error = open_listener(
            *inv4, tcp::endpoint(asio::ip::make_address("0.0.0.0"), port),
            false);
        const auto v6_error = open_listener(
            *inv6, tcp::endpoint(asio::ip::make_address("::"), port), true);
        if (v4_error && v6_error) {
            return std::unexpected(
                "directory transfer listen failed on IPv4 and IPv6");
        }
        if (v4_error) {
            inv4.reset();
            backage::log(
                LogLevel::warning,
                std::format("operation=directory.listen family=IPv4 "
                            "result=failed error={}",
                            v4_error.message()));
        }
        if (v6_error) {
            inv6.reset();
            backage::log(
                LogLevel::warning,
                std::format("operation=directory.listen family=IPv6 "
                            "result=failed error={}",
                            v6_error.message()));
        }
        if (inv4) {
            asio::co_spawn(*io, AcceptLoop(*inv4), asio::detached);
            backage::log(
                LogLevel::info,
                std::format("operation=directory.listen family=IPv4 port={}",
                            port));
        }
        if (inv6) {
            asio::co_spawn(*io, AcceptLoop(*inv6), asio::detached);
            backage::log(
                LogLevel::info,
                std::format("operation=directory.listen family=IPv6 port={}",
                            port));
        }
        thread = std::jthread([this] { io->run(); });
        return {};
    }

    void Stop() noexcept {
        stopping.store(true, std::memory_order_release);
        if (io) {
            io->stop();
        }
        if (inv4) {
            asio::error_code ignored;
            inv4->close(ignored);
        }
        if (inv6) {
            asio::error_code ignored;
            inv6->close(ignored);
        }
        if (thread.joinable()) {
            thread.join();
        }
        inv4.reset();
        inv6.reset();
        io.reset();
    }

    asio::awaitable<void> AcceptLoop(tcp::acceptor& acceptor) {
        while (acceptor.is_open()) {
            try {
                auto socket = co_await acceptor.async_accept(
                    asio::use_awaitable);
                if (active.load(std::memory_order_relaxed) >=
                    static_cast<int>(kMaxActiveConnections)) {
                    asio::error_code ignored;
                    socket.close(ignored);
                    continue;
                }
                active.fetch_add(1, std::memory_order_relaxed);
                asio::co_spawn(
                    *io, HandleClient(std::move(socket)),
                    [this](std::exception_ptr) {
                        active.fetch_sub(1, std::memory_order_relaxed);
                    });
            } catch (...) {
                break;
            }
        }
    }

    asio::awaitable<void> HandleClient(tcp::socket socket) {
        std::uint64_t transfer_id = 0;
        std::filesystem::path stage_path;
        std::filesystem::path final_path;
        IncomingDirectory incoming;
        bool accepted = false;
        DirectoryTransferState state = DirectoryTransferState::Idle;
        const auto set_state = [&](DirectoryTransferState next) {
            state = next;
            backage::log(
                LogLevel::info,
                std::format("operation=directory.state transfer_id={} state={}",
                            transfer_id, static_cast<int>(state)));
        };
        try {
            auto hello_frame = co_await ReadFrameAsync(socket);
            if (hello_frame.header.Type != static_cast<std::uint32_t>(
                                              BackgeType::CTC_CONNECTION_HELLO)) {
                co_return;
            }
            DirectoryHello peer_hello;
            if (!DecodeHello(hello_frame.payload, peer_hello)) {
                co_return;
            }
            co_await SendFrameAsync(
                socket, BackgeType::CTC_CONNECTION_HELLO,
                EncodeHello(HelloFromIdentity(self)));

            auto offer_frame = co_await ReadFrameAsync(socket);
            if (offer_frame.header.Type != static_cast<std::uint32_t>(
                                               BackgeType::CTC_DIRECTORY_OFFER)) {
                co_return;
            }
            DirectoryOffer offer;
            if (!DecodeOffer(offer_frame.payload, offer)) {
                co_return;
            }
            transfer_id = offer.transfer_id;
            incoming.sender = IdentityFromHello(
                peer_hello,
                RemoteIp(socket.remote_endpoint().address().to_string()));
            incoming.name = PathToUtf8(SafeRootName(offer.root_name));
            incoming.file_count = offer.file_count;
            incoming.directory_count = offer.directory_count;
            incoming.total_bytes = offer.total_bytes;

            DirectoryReceiveDecision decision;
            if (consent_handler) {
                decision = consent_handler(incoming);
            }
            DirectoryAccept accept;
            accept.transfer_id = transfer_id;
            accept.accepted = decision.accepted;
            accept.reason = decision.reason;
            co_await SendFrameAsync(socket, BackgeType::CTC_DIRECTORY_ACCEPT,
                                    EncodeAccept(accept));
            if (!decision.accepted) {
                co_return;
            }
            accepted = true;
            set_state(DirectoryTransferState::SendingManifest);

            std::vector<DirectoryEntryMeta> entries;
            std::map<std::string, DirectoryEntryMeta> expected_files;
            std::uint64_t directory_count = 0;
            std::uint64_t file_count = 0;
            std::uint64_t total_bytes = 0;
            while (true) {
                auto frame = co_await ReadFrameAsync(socket);
                const auto type = static_cast<BackgeType>(frame.header.Type);
                if (type == BackgeType::CTC_DIRECTORY_ENTRY) {
                    DirectoryEntryMeta entry;
                    if (!DecodeEntry(frame.payload, entry) ||
                        entry.transfer_id != transfer_id) {
                        throw asio::system_error(
                            asio::error::invalid_argument);
                    }
                    std::filesystem::path relative;
                    if (!SafeRelativePath(entry.relative_path, relative) ||
                        PathToGenericUtf8(relative) != entry.relative_path) {
                        throw asio::system_error(
                            asio::error::invalid_argument);
                    }
                    if (entry.kind == 0) {
                        ++directory_count;
                    } else if (entry.kind == 1) {
                        ++file_count;
                        total_bytes += entry.size;
                        if (!expected_files.emplace(entry.relative_path, entry)
                                 .second) {
                            throw asio::system_error(
                                asio::error::invalid_argument);
                        }
                    } else {
                        throw asio::system_error(
                            asio::error::invalid_argument);
                    }
                    entries.push_back(std::move(entry));
                } else if (type ==
                           BackgeType::CTC_DIRECTORY_MANIFEST_END) {
                    DirectoryManifestEnd end;
                    if (!DecodeManifestEnd(frame.payload, end) ||
                        end.transfer_id != transfer_id ||
                        end.directory_count != directory_count ||
                        end.file_count != file_count ||
                        end.total_bytes != total_bytes ||
                        directory_count != offer.directory_count ||
                        file_count != offer.file_count ||
                        total_bytes != offer.total_bytes) {
                        throw asio::system_error(
                            asio::error::invalid_argument);
                    }
                    break;
                } else {
                    throw asio::system_error(
                        asio::error::invalid_argument);
                }
            }

            std::filesystem::create_directories(decision.destination);
            final_path = UniquePath(decision.destination,
                                    SafeRootName(offer.root_name));
            stage_path = final_path;
            stage_path += ".part";
            std::filesystem::remove_all(stage_path);
            std::filesystem::create_directories(stage_path);
            for (const auto& entry : entries) {
                if (entry.kind == 0) {
                    std::filesystem::path relative;
                    SafeRelativePath(entry.relative_path, relative);
                    std::filesystem::create_directories(stage_path / relative);
                }
            }

            DirectoryManifestAck ack;
            ack.transfer_id = transfer_id;
            ack.accepted = true;
            co_await SendFrameAsync(socket,
                                    BackgeType::CTC_DIRECTORY_MANIFEST_ACK,
                                    EncodeManifestAck(ack));
            set_state(DirectoryTransferState::SendingFiles);

            std::uint64_t completed_files = 0;
            std::uint64_t completed_bytes = 0;
            while (true) {
                auto frame = co_await ReadFrameAsync(socket);
                const auto type = static_cast<BackgeType>(frame.header.Type);
                if (type == BackgeType::CTC_DIRECTORY_END) {
                    DirectoryEnd end;
                    if (!DecodeEnd(frame.payload, end) ||
                        end.transfer_id != transfer_id ||
                        end.directory_count != directory_count ||
                        end.file_count != file_count ||
                        end.total_bytes != total_bytes ||
                        completed_files != file_count ||
                        completed_bytes != total_bytes) {
                        throw asio::system_error(
                            asio::error::invalid_argument);
                    }
                    break;
                }
                if (type != BackgeType::CTC_DIRECTORY_FILE_BEGIN) {
                    throw asio::system_error(
                        asio::error::invalid_argument);
                }
                DirectoryFileBegin begin;
                if (!DecodeFileBegin(frame.payload, begin) ||
                    begin.transfer_id != transfer_id) {
                    throw asio::system_error(
                        asio::error::invalid_argument);
                }
                const auto found = expected_files.find(begin.relative_path);
                if (found == expected_files.end() ||
                    found->second.size != begin.size ||
                    found->second.hash != begin.hash) {
                    throw asio::system_error(
                        asio::error::invalid_argument);
                }
                std::filesystem::path relative;
                SafeRelativePath(begin.relative_path, relative);
                const auto target = stage_path / relative;
                std::filesystem::create_directories(target.parent_path());
                std::ofstream output(target, std::ios::binary | std::ios::trunc);
                if (!output) {
                    throw asio::system_error(
                        asio::error::invalid_argument);
                }
                std::uint64_t received = 0;
                while (true) {
                    auto chunk = co_await ReadFrameAsync(socket);
                    const auto chunk_type =
                        static_cast<BackgeType>(chunk.header.Type);
                    if (chunk_type == BackgeType::CTC_DIRECTORY_FILE_END) {
                        DirectoryFileBegin end;
                        if (!DecodeFileBegin(chunk.payload, end) ||
                            end.transfer_id != transfer_id ||
                            end.relative_path != begin.relative_path ||
                            end.size != received) {
                            throw asio::system_error(
                                asio::error::invalid_argument);
                        }
                        break;
                    }
                    if (chunk_type !=
                        BackgeType::CTC_DIRECTORY_FILE_CHUNK ||
                        chunk.payload.size() < 12) {
                        throw asio::system_error(
                            asio::error::invalid_argument);
                    }
                    const auto offset = ReadU64(chunk.payload, 0);
                    const auto length = ReadU32(chunk.payload, 8);
                    if (offset != received ||
                        12 + length > chunk.payload.size() ||
                        received + length > begin.size) {
                        throw asio::system_error(
                            asio::error::invalid_argument);
                    }
                    output.write(
                        reinterpret_cast<const char*>(chunk.payload.data() +
                                                      12),
                        static_cast<std::streamsize>(length));
                    if (!output) {
                        throw asio::system_error(
                            asio::error::invalid_argument);
                    }
                    received += length;
                }
                output.close();
                std::string hash_error;
                const auto actual_hash = HashFile(target, hash_error);
                DirectoryFileAck file_ack;
                file_ack.transfer_id = transfer_id;
                file_ack.relative_path = begin.relative_path;
                file_ack.accepted =
                    !actual_hash.empty() && actual_hash == begin.hash;
                file_ack.reason = file_ack.accepted ? "" : "hash mismatch";
                co_await SendFrameAsync(socket,
                                        BackgeType::CTC_DIRECTORY_FILE_ACK,
                                        EncodeFileAck(file_ack));
                if (!file_ack.accepted) {
                    throw asio::system_error(
                        asio::error::invalid_argument);
                }
                ++completed_files;
                completed_bytes += received;
            }
            std::filesystem::rename(stage_path, final_path);
            set_state(DirectoryTransferState::Completed);
            DirectoryComplete complete;
            complete.transfer_id = transfer_id;
            complete.accepted = true;
            co_await SendFrameAsync(socket,
                                    BackgeType::CTC_DIRECTORY_COMPLETE,
                                    EncodeComplete(complete));
            backage::log(
                LogLevel::info,
                std::format("operation=directory.received path={} files={} "
                            "dirs={} bytes={}",
                            PathToUtf8(final_path), file_count, directory_count,
                            total_bytes));
            if (complete_handler) {
                complete_handler(incoming, final_path, "");
            }
        } catch (const std::exception& exception) {
            set_state(DirectoryTransferState::Failed);
            if (!stage_path.empty()) {
                std::error_code ignored;
                std::filesystem::remove_all(stage_path, ignored);
            }
            if (accepted) {
                backage::log(
                    LogLevel::warning,
                    std::format("operation=directory.error transfer_id={} "
                                "error={}",
                                transfer_id, exception.what()));
            }
            backage::log(
                LogLevel::warning,
                std::format("operation=directory.failed transfer_id={} "
                            "error={}",
                            transfer_id, exception.what()));
            if (complete_handler) {
                complete_handler(incoming, {}, exception.what());
            }
        }
    }

    std::unique_ptr<asio::io_context> io;
    std::unique_ptr<tcp::acceptor> inv4;
    std::unique_ptr<tcp::acceptor> inv6;
    Identity self;
    DirectoryConsentHandler consent_handler;
    DirectoryCompleteHandler complete_handler;
    std::jthread thread;
    std::atomic<int> active{0};
    std::atomic<bool> stopping{true};
};

DirectoryTransferServer::DirectoryTransferServer()
    : impl_(std::make_unique<Impl>()) {}

DirectoryTransferServer::~DirectoryTransferServer() = default;

std::expected<void, std::string> DirectoryTransferServer::Start(
    std::uint16_t port, Identity self, DirectoryConsentHandler consent,
    DirectoryCompleteHandler complete) {
    return impl_->Start(port, std::move(self), std::move(consent),
                        std::move(complete));
}

void DirectoryTransferServer::Stop() noexcept {
    impl_->Stop();
}

bool DirectoryTransferServer::IsStopping() const noexcept {
    return impl_->stopping.load(std::memory_order_acquire);
}

std::expected<void, std::string> DirectoryTransferClient::SendDirectory(
    const std::string& host, std::uint16_t port, Identity self,
    const std::filesystem::path& directory, DirectoryProgressHandler progress,
    std::stop_token stop, std::uint32_t interface_index) {
    auto manifest = BuildDirectoryManifest(directory);
    if (!manifest) {
        return std::unexpected(manifest.error());
    }
    const auto transfer_id = NextTransferId();

    asio::io_context io;
    std::exception_ptr failure;
    co_spawn(
        io,
        [&]() -> asio::awaitable<void> {
            try {
                auto socket_holder = std::make_shared<tcp::socket>(io);
                tcp::socket& socket = *socket_holder;
                std::stop_callback cancel_callback(
                    stop, [socket_holder] {
                        asio::post(
                            socket_holder->get_executor(),
                            [socket_holder] {
                                asio::error_code ignored;
                                socket_holder->close(ignored);
                            });
                    });
                asio::error_code address_error;
                auto address = asio::ip::make_address(host, address_error);
                if (!address_error && address.is_v6() &&
                    address.to_v6().is_link_local()) {
                    auto link_local = address.to_v6();
                    link_local.scope_id(interface_index);
                    const std::array<tcp::endpoint, 1> endpoints{
                        tcp::endpoint(link_local, port)};
                    co_await WithTimeout(
                        socket,
                        asio::async_connect(socket, endpoints,
                                            asio::use_awaitable),
                        kConnectTimeout);
                } else {
                    tcp::resolver resolver(io);
                    const auto endpoints = co_await resolver.async_resolve(
                        host, std::to_string(port), asio::use_awaitable);
                    co_await WithTimeout(
                        socket,
                        asio::async_connect(socket, endpoints,
                                            asio::use_awaitable),
                        kConnectTimeout);
                }

                co_await SendFrameAsync(
                    socket, BackgeType::CTC_CONNECTION_HELLO,
                    EncodeHello(HelloFromIdentity(self)));
                auto hello = co_await ReadFrameAsync(socket);
                if (hello.header.Type != static_cast<std::uint32_t>(
                                              BackgeType::CTC_CONNECTION_HELLO)) {
                    throw asio::system_error(asio::error::invalid_argument);
                }

                DirectoryOffer offer;
                offer.transfer_id = transfer_id;
                offer.root_name = manifest->root_name;
                offer.directory_count = manifest->directory_count;
                offer.file_count = manifest->file_count;
                offer.total_bytes = manifest->total_bytes;
                co_await SendFrameAsync(
                    socket, BackgeType::CTC_DIRECTORY_OFFER,
                    EncodeOffer(offer));
                auto accept_frame = co_await ReadFrameAsync(socket);
                DirectoryAccept accept;
                if (accept_frame.header.Type !=
                        static_cast<std::uint32_t>(
                            BackgeType::CTC_DIRECTORY_ACCEPT) ||
                    !DecodeAccept(accept_frame.payload, accept) ||
                    accept.transfer_id != transfer_id || !accept.accepted) {
                    throw asio::system_error(asio::error::operation_aborted);
                }

                for (const auto& entry : manifest->entries) {
                    DirectoryEntryMeta meta;
                    meta.transfer_id = transfer_id;
                    meta.kind = entry.kind == DirectoryEntryKind::Directory
                                    ? 0U
                                    : 1U;
                    meta.relative_path = entry.relative_path;
                    meta.size = entry.size;
                    meta.modified_unix = entry.modified_unix;
                    meta.hash = entry.hash;
                    co_await SendFrameAsync(
                        socket, BackgeType::CTC_DIRECTORY_ENTRY,
                        EncodeEntry(meta));
                }
                DirectoryManifestEnd end;
                end.transfer_id = transfer_id;
                end.directory_count = manifest->directory_count;
                end.file_count = manifest->file_count;
                end.total_bytes = manifest->total_bytes;
                co_await SendFrameAsync(
                    socket, BackgeType::CTC_DIRECTORY_MANIFEST_END,
                    EncodeManifestEnd(end));
                auto ack_frame = co_await ReadFrameAsync(socket);
                DirectoryManifestAck ack;
                if (ack_frame.header.Type != static_cast<std::uint32_t>(
                                                 BackgeType::
                                                     CTC_DIRECTORY_MANIFEST_ACK) ||
                    !DecodeManifestAck(ack_frame.payload, ack) ||
                    ack.transfer_id != transfer_id || !ack.accepted) {
                    throw asio::system_error(asio::error::operation_aborted);
                }

                std::uint64_t files_done = 0;
                std::uint64_t bytes_done = 0;
                for (const auto& entry : manifest->entries) {
                    if (entry.kind == DirectoryEntryKind::Directory) {
                        continue;
                    }
                    if (stop.stop_requested()) {
                        throw asio::system_error(
                            asio::error::operation_aborted);
                    }
                    std::filesystem::path source =
                        directory / PathFromUtf8(entry.relative_path);
                    DirectoryFileBegin begin;
                    begin.transfer_id = transfer_id;
                    begin.relative_path = entry.relative_path;
                    begin.size = entry.size;
                    begin.hash = entry.hash;
                    co_await SendFrameAsync(
                        socket, BackgeType::CTC_DIRECTORY_FILE_BEGIN,
                        EncodeFileBegin(begin));
                    std::ifstream input(source, std::ios::binary);
                    if (!input) {
                        throw asio::system_error(
                            asio::error::invalid_argument);
                    }
                    std::array<char, kDirectoryChunkSize> buffer{};
                    std::uint64_t offset = 0;
                    while (offset < entry.size) {
                        const auto wanted = static_cast<std::streamsize>(
                            std::min<std::uint64_t>(
                                kDirectoryChunkSize, entry.size - offset));
                        input.read(buffer.data(), wanted);
                        const auto read = input.gcount();
                        if (read <= 0) {
                            throw asio::system_error(
                                asio::error::eof);
                        }
                        std::vector<std::byte> chunk;
                        chunk.reserve(8 + 4 + static_cast<std::size_t>(read));
                        PutU64(chunk, offset);
                        PutU32(chunk, static_cast<std::uint32_t>(read));
                        for (std::streamsize i = 0; i < read; ++i) {
                            chunk.push_back(
                                static_cast<std::byte>(buffer[i]));
                        }
                        co_await SendFrameAsync(
                            socket, BackgeType::CTC_DIRECTORY_FILE_CHUNK,
                            chunk);
                        offset += static_cast<std::uint64_t>(read);
                        if (progress) {
                            progress(DirectoryProgress{
                                DirectoryTransferState::SendingFiles,
                                entry.relative_path, files_done,
                                manifest->file_count,
                                bytes_done + offset,
                                manifest->total_bytes});
                        }
                    }
                    co_await SendFrameAsync(
                        socket, BackgeType::CTC_DIRECTORY_FILE_END,
                        EncodeFileBegin(begin));
                    auto file_ack_frame = co_await ReadFrameAsync(socket);
                    DirectoryFileAck file_ack;
                    if (file_ack_frame.header.Type !=
                            static_cast<std::uint32_t>(
                                BackgeType::CTC_DIRECTORY_FILE_ACK) ||
                        !DecodeFileAck(file_ack_frame.payload, file_ack) ||
                        file_ack.transfer_id != transfer_id ||
                        !file_ack.accepted) {
                        throw asio::system_error(
                            asio::error::operation_aborted);
                    }
                    ++files_done;
                    bytes_done += entry.size;
                }

                DirectoryEnd end_frame;
                end_frame.transfer_id = transfer_id;
                end_frame.directory_count = manifest->directory_count;
                end_frame.file_count = manifest->file_count;
                end_frame.total_bytes = manifest->total_bytes;
                co_await SendFrameAsync(socket, BackgeType::CTC_DIRECTORY_END,
                                        EncodeEnd(end_frame));
                auto complete_frame = co_await ReadFrameAsync(socket);
                DirectoryComplete complete;
                if (complete_frame.header.Type !=
                        static_cast<std::uint32_t>(
                            BackgeType::CTC_DIRECTORY_COMPLETE) ||
                    !DecodeComplete(complete_frame.payload, complete) ||
                    complete.transfer_id != transfer_id || !complete.accepted) {
                    throw asio::system_error(asio::error::operation_aborted);
                }
                backage::log(
                    LogLevel::info,
                    std::format("operation=directory.sent path={} files={} "
                                "dirs={} bytes={}",
                                PathToUtf8(directory), manifest->file_count,
                                manifest->directory_count,
                                manifest->total_bytes));
                if (progress) {
                    progress(DirectoryProgress{
                        DirectoryTransferState::Completed, {}, files_done,
                        manifest->file_count, bytes_done,
                        manifest->total_bytes});
                }
            } catch (...) {
                failure = std::current_exception();
            }
        },
        [&](std::exception_ptr exception) {
            if (exception) {
                failure = exception;
            }
        });
    io.run();

    if (failure) {
        try {
            std::rethrow_exception(failure);
        } catch (const std::exception& exception) {
            return std::unexpected(exception.what());
        } catch (...) {
            return std::unexpected("directory transfer failed");
        }
    }
    return {};
}

}  // namespace backage::transfer
