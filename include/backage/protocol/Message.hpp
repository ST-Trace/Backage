#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

#include "backage/protocol/BackgeType.hpp"

namespace backage::protocol {

// "BakC" / "BakS" in little-endian byte order.  The magic identifies the
// sender, so a client-to-server frame must carry kClientMagic and a
// server-to-client frame must carry kServerMagic.
inline constexpr std::uint32_t kClientMagic{0x436B6142};
inline constexpr std::uint32_t kServerMagic{0x536B6142};
inline constexpr std::size_t kHeaderSize{16};
inline constexpr std::uint32_t kMaxPayloadSize{1024U * 1024U};

// Fixed 16-byte wire header.  All fields are written to the wire in
// little-endian order by EncodeHeader(); do not memcpy the struct directly.
typedef struct alignas(16) BackageHeader {
    std::uint32_t Magic;
    std::uint32_t Type;
    std::uint64_t Length;
} BackageHeader;

static_assert(sizeof(BackageHeader) == 16);
static_assert(alignof(BackageHeader) == 16);

struct BackageMessage {
    BackageHeader Header{};
    std::vector<std::byte> Payload;
};

struct DecodedMessage {
    BackageMessage Message;
    std::size_t Consumed{};
};

enum class ErrorCode : std::uint8_t {
    buffer_too_small,
    bad_magic,
    unknown_message_type,
    payload_too_large,
    truncated_payload,
};

[[nodiscard]] std::array<std::byte, kHeaderSize>
EncodeHeader(const BackageHeader& header);

[[nodiscard]] std::uint32_t MagicForType(BackgeType type) noexcept;

[[nodiscard]] std::expected<BackageHeader, ErrorCode>
DecodeHeader(std::span<const std::byte> bytes);

[[nodiscard]] std::expected<std::vector<std::byte>, ErrorCode>
Encode(const BackageMessage& message);

[[nodiscard]] std::expected<DecodedMessage, ErrorCode>
Decode(std::span<const std::byte> bytes);

[[nodiscard]] std::string_view ToString(ErrorCode error) noexcept;

}  // namespace backage::protocol
