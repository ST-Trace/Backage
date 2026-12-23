#include "backage/transfer/FileTransfer.hpp"

#include <asio.hpp>
#include <asio/awaitable.hpp>
#include <asio/co_spawn.hpp>
#include <asio/detached.hpp>
#include <asio/experimental/awaitable_operators.hpp>
#include <asio/redirect_error.hpp>
#include <asio/thread_pool.hpp>
#include <asio/use_awaitable.hpp>
#include <blake3.h>
#include <glaze/msgpack.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <format>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "backage/Log.hpp"
#include "backage/protocol/BackgeType.hpp"
#include "backage/protocol/Message.hpp"

namespace backage::transfer {

namespace detail {

struct ConnectionHello {
    std::uint32_t version{1};
    std::uint64_t connection_id{};
    std::string node_id;
    std::string name;
    std::string ip;
    std::string platform;
};

struct FileOffer {
    std::uint64_t transfer_id{};
    std::string name;
    std::uint64_t size{};
};

struct FileAccept {
    std::uint64_t transfer_id{};
    bool accepted{};
    std::string reason;
};

struct FileBegin {
    std::uint64_t transfer_id{};
    std::string name;
    std::uint64_t size{};
};

struct FileEnd {
    std::uint64_t transfer_id{};
    std::uint64_t size{};
};

struct FileHash {
    std::uint64_t transfer_id{};
    std::string hash;
};

struct FileError {
    std::uint64_t transfer_id{};
    std::string reason;
};

}  // namespace detail

}  // namespace backage::transfer

namespace glz {

template <>
struct meta<backage::transfer::detail::ConnectionHello> {
    using T = backage::transfer::detail::ConnectionHello;
    static constexpr auto value =
        object("version", &T::version, "connection_id", &T::connection_id,
               "node_id", &T::node_id, "name", &T::name, "ip", &T::ip,
               "platform", &T::platform);
};

template <>
struct meta<backage::transfer::detail::FileOffer> {
    using T = backage::transfer::detail::FileOffer;
    static constexpr auto value =
        object("transfer_id", &T::transfer_id, "name", &T::name, "size",
               &T::size);
};

template <>
struct meta<backage::transfer::detail::FileAccept> {
    using T = backage::transfer::detail::FileAccept;
    static constexpr auto value =
        object("transfer_id", &T::transfer_id, "accepted", &T::accepted,
               "reason", &T::reason);
};

template <>
struct meta<backage::transfer::detail::FileBegin> {
    using T = backage::transfer::detail::FileBegin;
    static constexpr auto value =
        object("transfer_id", &T::transfer_id, "name", &T::name, "size",
               &T::size);
};

template <>
struct meta<backage::transfer::detail::FileEnd> {
    using T = backage::transfer::detail::FileEnd;
    static constexpr auto value =
        object("transfer_id", &T::transfer_id, "size", &T::size);
};

template <>
struct meta<backage::transfer::detail::FileHash> {
    using T = backage::transfer::detail::FileHash;
    static constexpr auto value =
        object("transfer_id", &T::transfer_id, "hash", &T::hash);
};

template <>
struct meta<backage::transfer::detail::FileError> {
    using T = backage::transfer::detail::FileError;
    static constexpr auto value =
        object("transfer_id", &T::transfer_id, "reason", &T::reason);
};

}  // namespace glz

namespace backage::transfer {
namespace {

using asio::ip::tcp;
using protocol::BackgeType;
using protocol::BackageHeader;
using protocol::BackageMessage;
using namespace asio::experimental::awaitable_operators;

constexpr std::size_t kMaxActiveConnections = 4;
constexpr std::size_t kMaxHashThreads = 4;

std::filesystem::path PathFromUtf8(std::string_view value) {
    return std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(value.data()), value.size()));
}

std::string PathToUtf8(const std::filesystem::path& path) {
    const auto value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()),
                       value.size());
}

struct Frame {
    BackageHeader header{};
    std::vector<std::byte> payload;
};

std::uint64_t NextTransferId() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now).count());
}

void AppendU32(std::vector<std::byte>& out, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xFFU));
    }
}

void AppendU64(std::vector<std::byte>& out, std::uint64_t value) {
    for (int shift = 0; shift < 64; shift += 8) {
        out.push_back(static_cast<std::byte>((value >> shift) & 0xFFU));
    }
}

std::uint32_t ReadU32(const std::vector<std::byte>& data, std::size_t offset) {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
        value |= static_cast<std::uint32_t>(data[offset + i]) << (i * 8);
    }
    return value;
}

std::uint64_t ReadU64(const std::vector<std::byte>& data, std::size_t offset) {
    std::uint64_t value = 0;
    for (int i = 0; i < 8; ++i) {
        value |= static_cast<std::uint64_t>(data[offset + i]) << (i * 8);
    }
    return value;
}

template <typename T>
std::vector<std::byte> EncodeMeta(const T& value) {
    std::string buffer;
    const auto error = glz::write_msgpack(value, buffer);
    if (error) {
        return {};
    }
    std::vector<std::byte> result(buffer.size());
    std::memcpy(result.data(), buffer.data(), buffer.size());
    return result;
}

template <typename T>
bool DecodeMeta(const std::vector<std::byte>& payload, T& value) {
    const std::string_view view(
        reinterpret_cast<const char*>(payload.data()), payload.size());
    return !glz::read_msgpack(value, view);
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
    auto header_bytes =
        co_await ReadExactAsync(socket, protocol::kHeaderSize);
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
                                     const std::vector<std::byte>& payload) {    BackageMessage message;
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

asio::thread_pool& FilePool() {
    static asio::thread_pool pool{2};
    return pool;
}

asio::awaitable<std::size_t> ReadFileSomeAsync(std::ifstream& file,
                                                std::span<std::byte> buffer) {
    // Asio stream_file is only available on platforms with native async file
    // support (IOCP or io_uring). Use a small bounded thread pool for portable
    // Linux/Windows builds while keeping the coroutine non-blocking.
    co_await asio::post(FilePool(), asio::use_awaitable);
    file.read(reinterpret_cast<char*>(buffer.data()),
              static_cast<std::streamsize>(buffer.size()));
    if (!file && !file.eof()) {
        throw asio::system_error(asio::error::invalid_argument);
    }
    co_return static_cast<std::size_t>(file.gcount());
}

asio::awaitable<std::size_t> WriteFileSomeAsync(
    std::ofstream& file, std::span<const std::byte> buffer) {
    co_await asio::post(FilePool(), asio::use_awaitable);
    file.write(reinterpret_cast<const char*>(buffer.data()),
               static_cast<std::streamsize>(buffer.size()));
    if (!file) {
        throw asio::system_error(asio::error::invalid_argument);
    }
    co_return buffer.size();
}

asio::awaitable<void> WriteFileAllAsync(
    std::ofstream& file, std::span<const std::byte> buffer) {
    std::size_t written = 0;
    while (written < buffer.size()) {
        const auto count = co_await WriteFileSomeAsync(
            file, buffer.subspan(written));
        if (count == 0) {
            throw asio::system_error(asio::error::eof);
        }
        written += count;
    }
}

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

std::string Blake3File(const std::filesystem::path& path, std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "cannot open received file for hashing";
        return {};
    }
    blake3_hasher hasher;
    blake3_hasher_init(&hasher);
    std::array<char, kChunkSize> buffer{};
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

std::string JsonEscape(std::string_view input) {
    std::string result;
    for (const char ch : input) {
        switch (ch) {
            case '\\':
                result += "\\\\";
                break;
            case '"':
                result += "\\\"";
                break;
            case '\n':
                result += "\\n";
                break;
            case '\r':
                result += "\\r";
                break;
            case '\t':
                result += "\\t";
                break;
            default:
                result += ch;
                break;
        }
    }
    return result;
}

std::string NowString() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &time);
#else
    localtime_r(&time, &tm);
#endif
    return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}", tm.tm_year + 1900,
                       tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min,
                       tm.tm_sec);
}

std::filesystem::path SafeFilename(const std::string& name) {
    std::filesystem::path candidate = PathFromUtf8(name);
    auto filename = candidate.filename();
    if (filename.empty() || filename == "." || filename == "..") {
        return "received.bin";
    }
    return filename;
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
        candidate = directory /
                    PathFromUtf8(stem + " (" + std::to_string(index) + ")" +
                                 extension);
        if (!std::filesystem::exists(candidate)) {
            return candidate;
        }
    }
    return directory / PathFromUtf8(stem + "-received" + extension);
}

void WriteInfo(const std::filesystem::path& file, const Identity& sender,
               std::uint64_t size, const std::string& hash) {
    std::filesystem::path info_path = file;
    info_path += ".info";
    std::ofstream output(info_path, std::ios::binary);
    if (!output) {
        return;
    }
    output << "{\n"
           << "  \"format\": 1,\n"
           << "  \"sender\": {\n"
           << "    \"node_id\": \"" << JsonEscape(sender.node_id) << "\",\n"
           << "    \"name\": \"" << JsonEscape(sender.name) << "\",\n"
           << "    \"ip\": \"" << JsonEscape(sender.ip) << "\"\n"
           << "  },\n"
           << "  \"file\": {\n"
           << "    \"name\": \"" << JsonEscape(PathToUtf8(file.filename()))
           << "\",\n"
           << "    \"size\": " << size << "\n"
           << "  },\n"
           << "  \"received_at\": \"" << NowString() << "\",\n"
           << "  \"hash\": {\n"
           << "    \"algorithm\": \"blake3\",\n"
           << "    \"value\": \"" << hash << "\"\n"
           << "  },\n"
           << "  \"verification\": \"computed\"\n"
           << "}\n";
}

Identity IdentityFromHello(const detail::ConnectionHello& hello,
                           std::string remote) {
    Identity identity;
    identity.node_id = hello.node_id;
    identity.name = hello.name;
    identity.ip = hello.ip.empty() ? std::move(remote) : hello.ip;
    identity.platform = hello.platform;
    return identity;
}

detail::ConnectionHello HelloFromIdentity(const Identity& identity) {
    detail::ConnectionHello hello;
    hello.connection_id = NextTransferId();
    hello.node_id = identity.node_id;
    hello.name = identity.name;
    hello.ip = identity.ip;
    hello.platform = identity.platform;
    return hello;
}

std::string RemoteIp(const std::string& endpoint) {
    const auto colon = endpoint.rfind(':');
    if (colon == std::string::npos) {
        return endpoint;
    }
    return endpoint.substr(0, colon);
}

}  // namespace

struct FileTransferServer::Impl {
    ~Impl() { Stop(); }

    std::expected<void, std::string>
    Start(std::uint16_t port, Identity identity, ConsentHandler consent,
          CompleteHandler complete) {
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
                "file transfer listen failed on both IPv4 and IPv6");
        }
        if (v4_error) {
            inv4.reset();
            backage::log(
                LogLevel::warning,
                std::format("operation=file.listen family=IPv4 "
                            "result=failed error={}",
                            v4_error.message()));
        } else {
            backage::log(LogLevel::info,
                         std::format("operation=file.listen family=IPv4 "
                                     "port={}",
                                     port));
        }
        if (v6_error) {
            inv6.reset();
            backage::log(
                LogLevel::warning,
                std::format("operation=file.listen family=IPv6 "
                            "result=failed error={}",
                            v6_error.message()));
        } else {
            backage::log(LogLevel::info,
                         std::format("operation=file.listen family=IPv6 "
                                     "port={}",
                                     port));
        }

        if (inv4) {
            asio::co_spawn(*io, AcceptLoop(*inv4), asio::detached);
        }
        if (inv6) {
            asio::co_spawn(*io, AcceptLoop(*inv6), asio::detached);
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
        {
            std::lock_guard lock(hash_mutex);
            for (auto& hasher : hash_threads) {
                hasher.request_stop();
            }
            for (auto& hasher : hash_threads) {
                if (hasher.joinable()) {
                    hasher.join();
                }
            }
            hash_threads.clear();
        }
    }

    asio::awaitable<void> AcceptLoop(tcp::acceptor& acceptor) {
        while (acceptor.is_open()) {
            try {
                auto socket = co_await acceptor.async_accept(
                    asio::use_awaitable);
                if (active_connections.load(std::memory_order_relaxed) >=
                    kMaxActiveConnections) {
                    asio::error_code ignored;
                    socket.close(ignored);
                    continue;
                }
                active_connections.fetch_add(1, std::memory_order_relaxed);
                asio::co_spawn(
                    *io, HandleClient(std::move(socket)),
                    [this](std::exception_ptr) {
                        active_connections.fetch_sub(
                            1, std::memory_order_relaxed);
                    });
            } catch (...) {
                break;
            }
        }
    }

    asio::awaitable<void> HandleClient(tcp::socket socket) {
        try {
            auto hello_frame = co_await ReadFrameAsync(socket);
            if (hello_frame.header.Type !=
                static_cast<std::uint32_t>(BackgeType::CTC_CONNECTION_HELLO)) {
                co_return;
            }
            detail::ConnectionHello peer_hello;
            if (!DecodeMeta(hello_frame.payload, peer_hello)) {
                co_return;
            }

            co_await SendFrameAsync(
                socket, BackgeType::CTC_CONNECTION_HELLO,
                EncodeMeta(HelloFromIdentity(self)));

            auto offer_frame = co_await ReadFrameAsync(socket);
            if (offer_frame.header.Type !=
                static_cast<std::uint32_t>(BackgeType::CTC_FILE_OFFER)) {
                co_return;
            }
            detail::FileOffer offer;
            if (!DecodeMeta(offer_frame.payload, offer)) {
                co_return;
            }

            IncomingFile incoming;
            incoming.sender = IdentityFromHello(
                peer_hello, RemoteIp(socket.remote_endpoint().address().to_string()));
            incoming.name = PathToUtf8(SafeFilename(offer.name));
            incoming.size = offer.size;
            backage::log(
                LogLevel::info,
                std::format("operation=file.offer.received transfer_id={} "
                            "name={} size={} sender={} ip={}",
                            offer.transfer_id, incoming.name, incoming.size,
                            incoming.sender.name, incoming.sender.ip));

            ReceiveDecision decision;
            if (consent_handler) {
                decision = consent_handler(incoming);
            }

            detail::FileAccept accept;
            accept.transfer_id = offer.transfer_id;
            accept.accepted = decision.accepted;
            accept.reason = decision.reason;
            co_await SendFrameAsync(
                socket, BackgeType::CTC_FILE_ACCEPT_RESULT,
                EncodeMeta(accept));
            if (!decision.accepted) {
                backage::log(
                    LogLevel::info,
                    std::format("operation=file.request result=rejected "
                                "transfer_id={} reason={}",
                                offer.transfer_id, decision.reason));
                co_return;
            }

            auto begin_frame = co_await ReadFrameAsync(socket);
            if (begin_frame.header.Type !=
                static_cast<std::uint32_t>(BackgeType::CTC_FILE_BEGIN)) {
                co_return;
            }
            detail::FileBegin begin;
            if (!DecodeMeta(begin_frame.payload, begin) ||
                begin.transfer_id != offer.transfer_id ||
                begin.size != offer.size) {
                co_return;
            }

            std::error_code error;
            std::filesystem::create_directories(decision.destination, error);
            if (error) {
                co_return;
            }
            const auto final_path =
                UniquePath(decision.destination, SafeFilename(incoming.name));
            std::filesystem::path part_path = final_path;
            part_path += ".part";
            std::ofstream output(part_path, std::ios::binary | std::ios::trunc);
            if (!output) {
                co_return;
            }

            std::uint64_t received = 0;
            bool complete = false;
            while (true) {
                auto frame = co_await ReadFrameAsync(socket);
                const auto type = static_cast<BackgeType>(frame.header.Type);
                if (type == BackgeType::CTC_FILE_CHUNK) {
                    if (frame.payload.size() < 24) {
                        break;
                    }
                    const auto transfer_id = ReadU64(frame.payload, 0);
                    const auto offset = ReadU64(frame.payload, 8);
                    const auto length = ReadU32(frame.payload, 16);
                    if (transfer_id != offer.transfer_id ||
                        24 + length > frame.payload.size() ||
                        offset != received || received + length > offer.size) {
                        break;
                    }
                    const auto data = std::span<const std::byte>(
                        frame.payload.data() + 24, length);
                    co_await WriteFileAllAsync(output, data);
                    received += length;
                } else if (type == BackgeType::CTC_FILE_END) {
                    detail::FileEnd end;
                    if (!DecodeMeta(frame.payload, end) ||
                        end.transfer_id != offer.transfer_id ||
                        end.size != received) {
                        break;
                    }
                    complete = true;
                    break;
                }
            }
            output.close();


            if (!complete || received != offer.size) {
                std::filesystem::remove(part_path, error);
                co_return;
            }
            std::filesystem::rename(part_path, final_path, error);
            if (error) {
                std::filesystem::remove(part_path, error);
                co_return;
            }
            backage::log(
                LogLevel::info,
                std::format("operation=file.received transfer_id={} path={} "
                            "bytes={}",
                            offer.transfer_id, PathToUtf8(final_path), received));

            std::lock_guard lock(hash_mutex);
            while (hash_threads.size() >= kMaxHashThreads) {
                if (hash_threads.front().joinable()) {
                    hash_threads.front().join();
                }
                hash_threads.erase(hash_threads.begin());
            }
            hash_threads.emplace_back(
                [this, incoming, final_path, received](std::stop_token) {
                    std::string hash_error;
                    const auto hash = Blake3File(final_path, hash_error);
                    if (!hash.empty()) {
                        WriteInfo(final_path, incoming.sender, received, hash);
                    }
                    backage::log(
                        hash.empty() ? LogLevel::error : LogLevel::info,
                        std::format("operation=file.hash result={} path={} "
                                    "hash={} error={}",
                                    hash.empty() ? "failed" : "ok",
                                    PathToUtf8(final_path), hash, hash_error));
                    if (complete_handler) {
                        complete_handler(incoming, final_path, hash, hash_error);
                    }
                });
        } catch (const std::exception& exception) {
            backage::log(
                LogLevel::warning,
                std::format("operation=file.connection result=closed error={}",
                            exception.what()));
        }
    }

    std::unique_ptr<asio::io_context> io;
    std::unique_ptr<tcp::acceptor> inv4;
    std::unique_ptr<tcp::acceptor> inv6;
    Identity self;
    ConsentHandler consent_handler;
    CompleteHandler complete_handler;
    std::jthread thread;
    std::atomic<int> active_connections{0};
    std::atomic<bool> stopping{true};
    std::mutex hash_mutex;
    std::vector<std::jthread> hash_threads;
};

FileTransferServer::FileTransferServer()
    : impl_(std::make_unique<Impl>()) {}

FileTransferServer::~FileTransferServer() = default;

std::expected<void, std::string> FileTransferServer::Start(
    std::uint16_t port, Identity self, ConsentHandler consent,
    CompleteHandler complete) {
    return impl_->Start(port, std::move(self), std::move(consent),
                        std::move(complete));
}

void FileTransferServer::Stop() noexcept {
    impl_->Stop();
}

bool FileTransferServer::IsStopping() const noexcept {
    return impl_->stopping.load(std::memory_order_acquire);
}

std::expected<LocalFileInfo, std::string>
FileTransferClient::ComputeFileInfo(const std::filesystem::path& file) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error)) {
        return std::unexpected("file does not exist: " + PathToUtf8(file));
    }
    const auto size = std::filesystem::file_size(file, error);
    if (error) {
        return std::unexpected("cannot read file size");
    }
    std::string hash_error;
    const auto hash = Blake3File(file, hash_error);
    if (hash.empty()) {
        return std::unexpected(hash_error);
    }
    return LocalFileInfo{static_cast<std::uint64_t>(size), hash};
}

std::expected<void, std::string>
FileTransferClient::WriteLocalInfo(const std::filesystem::path& file) {
    auto info = ComputeFileInfo(file);
    if (!info) {
        return std::unexpected(info.error());
    }

    std::filesystem::path info_path = file;
    info_path += ".info";
    std::ofstream output(info_path, std::ios::binary);
    if (!output) {
        return std::unexpected("cannot write .info file");
    }
    output << "{\n"
           << "  \"format\": 1,\n"
           << "  \"source\": \"local\",\n"
           << "  \"file\": {\n"
           << "    \"name\": \"" << JsonEscape(PathToUtf8(file.filename()))
           << "\",\n"
           << "    \"size\": " << info->size << "\n"
           << "  },\n"
           << "  \"computed_at\": \"" << NowString() << "\",\n"
           << "  \"hash\": {\n"
           << "    \"algorithm\": \"blake3\",\n"
           << "    \"value\": \"" << info->hash << "\"\n"
           << "  },\n"
           << "  \"verification\": \"computed\"\n"
           << "}\n";
    if (!output) {
        return std::unexpected("cannot write .info file");
    }
    return {};
}

std::expected<void, std::string> FileTransferClient::SendFile(
    const std::string& host, std::uint16_t port, Identity self,
    const std::filesystem::path& file, ProgressHandler progress,
    std::stop_token stop, std::uint32_t interface_index) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error)) {
        return std::unexpected("file does not exist: " + PathToUtf8(file));
    }
    const auto size = std::filesystem::file_size(file, error);
    if (error) {
        return std::unexpected("cannot read file size");
    }

    asio::io_context io;
    std::exception_ptr failure;
    std::expected<void, std::string> result;

    const auto transfer_id = NextTransferId();
    const auto offer_name = PathToUtf8(file.filename());
    const auto offer_size = size;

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
                    if (interface_index == 0) {
                        backage::log(
                            LogLevel::warning,
                            std::format("operation=file.connect "
                                        "warning=link_local_without_scope "
                                        "target={}",
                                        host));
                    }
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
                backage::log(
                    LogLevel::info,
                    std::format("operation=file.connect result=ok "
                                "target={}:{}",
                                host, port));
                asio::error_code socket_error;
                socket.set_option(tcp::no_delay(true), socket_error);
                co_await SendFrameAsync(
                    socket, BackgeType::CTC_CONNECTION_HELLO,
                    EncodeMeta(HelloFromIdentity(self)));
                auto hello = co_await ReadFrameAsync(socket);
                if (hello.header.Type != static_cast<std::uint32_t>(
                                              BackgeType::CTC_CONNECTION_HELLO)) {
                    throw asio::system_error(asio::error::invalid_argument);
                }

                detail::FileOffer offer;
                offer.transfer_id = transfer_id;
                offer.name = offer_name;
                offer.size = offer_size;
                co_await SendFrameAsync(socket, BackgeType::CTC_FILE_OFFER,
                                        EncodeMeta(offer));

                auto accept_frame = co_await ReadFrameAsync(socket);
                detail::FileAccept accept;
                if (accept_frame.header.Type !=
                        static_cast<std::uint32_t>(
                            BackgeType::CTC_FILE_ACCEPT_RESULT) ||
                    !DecodeMeta(accept_frame.payload, accept) ||
                    !accept.accepted || accept.transfer_id != transfer_id) {
                    throw asio::system_error(asio::error::operation_aborted);
                }

                detail::FileBegin begin;
                begin.transfer_id = transfer_id;
                begin.name = offer_name;
                begin.size = offer_size;
                co_await SendFrameAsync(socket, BackgeType::CTC_FILE_BEGIN,
                                        EncodeMeta(begin));

                blake3_hasher hasher;
                blake3_hasher_init(&hasher);
                std::ifstream input(file, std::ios::binary);
                if (!input) {
                    throw asio::system_error(
                        asio::error::invalid_argument);
                }
                std::array<char, kChunkSize> buffer{};
                std::uint64_t offset = 0;
                while (offset < offer_size) {
                    if (stop.stop_requested()) {
                        throw asio::system_error(
                            asio::error::operation_aborted);
                    }
                    const auto wanted = static_cast<std::size_t>(
                        std::min<std::uint64_t>(kChunkSize,
                                                offer_size - offset));
                    const auto read = co_await ReadFileSomeAsync(
                        input, std::span<std::byte>(
                                   reinterpret_cast<std::byte*>(buffer.data()),
                                   wanted));
                    if (read == 0) {
                        throw asio::system_error(asio::error::eof);
                    }
                    std::vector<std::byte> payload;
                    payload.reserve(24 + static_cast<std::size_t>(read));
                    AppendU64(payload, transfer_id);
                    AppendU64(payload, offset);
                    AppendU32(payload, static_cast<std::uint32_t>(read));
                    AppendU32(payload, 0);
                    for (std::size_t i = 0; i < read; ++i) {
                        payload.push_back(
                            static_cast<std::byte>(buffer[i]));
                    }
                    blake3_hasher_update(&hasher, buffer.data(), read);
                    co_await SendFrameAsync(socket, BackgeType::CTC_FILE_CHUNK,
                                            payload);
                    offset += static_cast<std::uint64_t>(read);
                    if (progress) {
                        progress(Progress{offset, offer_size});
                    }
                }
                input.close();
                if (offset != offer_size) {
                    throw asio::system_error(asio::error::invalid_argument);
                }
                if (stop.stop_requested()) {
                    throw asio::system_error(asio::error::operation_aborted);
                }
                detail::FileEnd end;
                end.transfer_id = transfer_id;
                end.size = offset;
                co_await SendFrameAsync(socket, BackgeType::CTC_FILE_END,
                                        EncodeMeta(end));

                std::array<std::uint8_t, BLAKE3_OUT_LEN> digest{};
                blake3_hasher_finalize(&hasher, digest.data(), digest.size());
                detail::FileHash hash;
                hash.transfer_id = transfer_id;
                hash.hash = Hex(digest);
                co_await SendFrameAsync(socket, BackgeType::CTC_FILE_HASH,
                                        EncodeMeta(hash));
                backage::log(
                    LogLevel::info,
                    std::format("operation=file.send.complete "
                                "transfer_id={} bytes={}",
                                transfer_id, offset));
                asio::error_code ignored;
                socket.shutdown(tcp::socket::shutdown_both, ignored);
                socket.close(ignored);
            } catch (const std::exception&) {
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
            backage::log(
                LogLevel::error,
                std::format("operation=file.send result=failed error={}",
                            exception.what()));
            return std::unexpected(exception.what());
        } catch (...) {
            return std::unexpected("file transfer failed");
        }
    }
    return {};
}

}  // namespace backage::transfer
