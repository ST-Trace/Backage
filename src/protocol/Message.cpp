#include "backage/protocol/Message.hpp"

#include <format>
#include <utility>

#include "backage/Log.hpp"

namespace backage::protocol {
namespace {

void WriteLe32(std::byte* out, std::uint32_t value) {
    out[0] = std::byte{static_cast<unsigned char>(value & 0xFFU)};
    out[1] = std::byte{static_cast<unsigned char>((value >> 8U) & 0xFFU)};
    out[2] = std::byte{static_cast<unsigned char>((value >> 16U) & 0xFFU)};
    out[3] = std::byte{static_cast<unsigned char>((value >> 24U) & 0xFFU)};
}

void WriteLe64(std::byte* out, std::uint64_t value) {
    for (std::size_t index = 0; index < 8; ++index) {
        out[index] = std::byte{
            static_cast<unsigned char>((value >> (index * 8U)) & 0xFFU)};
    }
}

std::uint32_t ReadLe32(const std::byte* in) {
    return std::to_integer<std::uint32_t>(in[0]) |
           (std::to_integer<std::uint32_t>(in[1]) << 8U) |
           (std::to_integer<std::uint32_t>(in[2]) << 16U) |
           (std::to_integer<std::uint32_t>(in[3]) << 24U);
}

std::uint64_t ReadLe64(const std::byte* in) {
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 8; ++index) {
        value |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(in[index]))
                 << (index * 8U);
    }
    return value;
}

}  // namespace

std::array<std::byte, kHeaderSize> EncodeHeader(const BackageHeader& header) {
    std::array<std::byte, kHeaderSize> bytes{};
    WriteLe32(bytes.data(), header.Magic);
    WriteLe32(bytes.data() + 4, header.Type);
    WriteLe64(bytes.data() + 8, header.Length);
    return bytes;
}

std::uint32_t MagicForType(BackgeType type) noexcept {
    switch (type) {
        case BackgeType::STC_VERSION_CHECK:
        case BackgeType::STC_WELCOME:
        case BackgeType::STC_PONG:
        case BackgeType::STC_ERROR:
        case BackgeType::STC_ACCOUNT_RESPONSE:
        case BackgeType::STC_TEXT_MESSAGE:
        case BackgeType::STC_TEXT_ACK:
        case BackgeType::STC_LARGE_TEXT:
        case BackgeType::STC_IMAGE_ACCEPT:
        case BackgeType::STC_IMAGE_REJECT:
        case BackgeType::STC_IMAGE_CANCEL_ACK:
        case BackgeType::STC_IMAGE_DATA:
        case BackgeType::STC_IMAGE_ACK:
        case BackgeType::STC_VOICE_ACCEPT:
        case BackgeType::STC_VOICE_REJECT:
        case BackgeType::STC_VOICE_CANCEL_ACK:
        case BackgeType::STC_VOICE_DATA:
        case BackgeType::STC_VOICE_ACK:
        case BackgeType::STC_VIDEO_ACCEPT:
        case BackgeType::STC_VIDEO_REJECT:
        case BackgeType::STC_VIDEO_CANCEL_ACK:
        case BackgeType::STC_VIDEO_DATA:
        case BackgeType::STC_VIDEO_ACK:
        case BackgeType::STC_FILE_ACCEPT:
        case BackgeType::STC_FILE_REJECT:
        case BackgeType::STC_FILE_CANCEL_ACK:
        case BackgeType::STC_FILE_HEAD_ACK:
        case BackgeType::STC_FILE_TAIL_ACK:
        case BackgeType::STC_FILE_CHUNK_ACK:
        case BackgeType::STC_FILE_ERROR:
        case BackgeType::STC_FILE_DIRECTORY:
        case BackgeType::STC_FILE_REQUEST_RESPONSE:
        case BackgeType::STC_FILE_HEAD:
        case BackgeType::STC_FILE_TAIL:
        case BackgeType::STC_FILE_CANCEL:
        case BackgeType::STC_FILE_DATA:
        case BackgeType::STC_PROJECT_CREATE_RESPONSE:
        case BackgeType::STC_PROJECT_DELETE_RESPONSE:
        case BackgeType::STC_PROJECT_DOWNLOAD_RESPONSE:
        case BackgeType::STC_PROJECT_SYNC_RESPONSE:
        case BackgeType::STC_PROJECT_PULL_RESPONSE:
        case BackgeType::STC_PROJECT_PUSH_RESPONSE:
        case BackgeType::STC_PROJECT_DATA:
            return kServerMagic;
        case BackgeType::CTC_FILES:
        case BackgeType::CTC_FILE_ACCEPT:
        case BackgeType::CTC_FILE_CANCEL:
        case BackgeType::CTC_TEXT:
        case BackgeType::CTC_IMAGE:
        case BackgeType::CTC_VOICE:
        case BackgeType::CTC_VIDEO:
        case BackgeType::CTC_PROJECT:
            return kClientMagic;
        default:
            return kClientMagic;
    }
}

std::expected<BackageHeader, ErrorCode>
DecodeHeader(std::span<const std::byte> bytes) {
    if (bytes.size() < kHeaderSize) {
        return std::unexpected(ErrorCode::buffer_too_small);
    }

    BackageHeader header{};
    header.Magic = ReadLe32(bytes.data());
    header.Type = ReadLe32(bytes.data() + 4);
    header.Length = ReadLe64(bytes.data() + 8);

    if (!IsKnownBackgeType(header.Type)) {
        return std::unexpected(ErrorCode::unknown_message_type);
    }
    if (header.Magic !=
        MagicForType(static_cast<BackgeType>(header.Type))) {
        return std::unexpected(ErrorCode::bad_magic);
    }
    if (header.Length > kMaxPayloadSize) {
        return std::unexpected(ErrorCode::payload_too_large);
    }

    return header;
}

std::expected<std::vector<std::byte>, ErrorCode>
Encode(const BackageMessage& message) {
    if (message.Payload.size() > kMaxPayloadSize) {
        return std::unexpected(ErrorCode::payload_too_large);
    }
    if (!IsKnownBackgeType(message.Header.Type)) {
        return std::unexpected(ErrorCode::unknown_message_type);
    }

    BackageHeader header = message.Header;
    header.Magic = MagicForType(static_cast<BackgeType>(header.Type));
    header.Length = static_cast<std::uint64_t>(message.Payload.size());

    const auto encoded_header = EncodeHeader(header);
    std::vector<std::byte> bytes;
    bytes.reserve(kHeaderSize + message.Payload.size());
    bytes.insert(bytes.end(), encoded_header.begin(), encoded_header.end());
    bytes.insert(bytes.end(), message.Payload.begin(), message.Payload.end());
    log(LogLevel::debug,
        std::format("operation=protocol.encode message_id={} message_type={} "
                    "magic=0x{:08X} payload_bytes={} frame_bytes={}",
                    header.Type, ToString(static_cast<BackgeType>(header.Type)),
                    header.Magic, message.Payload.size(), bytes.size()));
    return bytes;
}

std::expected<DecodedMessage, ErrorCode>
Decode(std::span<const std::byte> bytes) {
    auto header = DecodeHeader(bytes);
    if (!header) {
        return std::unexpected(header.error());
    }

    const auto required_size =
        kHeaderSize + static_cast<std::size_t>(header->Length);
    if (bytes.size() < required_size) {
        return std::unexpected(ErrorCode::truncated_payload);
    }

    DecodedMessage decoded;
    decoded.Message.Header = *header;
    decoded.Message.Payload.assign(bytes.begin() + kHeaderSize,
                                   bytes.begin() + required_size);
    decoded.Consumed = required_size;
    log(LogLevel::debug,
        std::format("operation=protocol.decode message_id={} message_type={} "
                    "magic=0x{:08X} payload_bytes={} consumed={}",
                    decoded.Message.Header.Type,
                    ToString(static_cast<BackgeType>(
                        decoded.Message.Header.Type)),
                    decoded.Message.Header.Magic,
                    decoded.Message.Payload.size(), decoded.Consumed));
    return decoded;
}

std::string_view ToString(ErrorCode error) noexcept {
    switch (error) {
        case ErrorCode::buffer_too_small:
            return "buffer too small";
        case ErrorCode::bad_magic:
            return "bad magic";
        case ErrorCode::unknown_message_type:
            return "unknown message type";
        case ErrorCode::payload_too_large:
            return "payload too large";
        case ErrorCode::truncated_payload:
            return "truncated payload";
    }
    return "unknown protocol error";
}

}  // namespace backage::protocol
