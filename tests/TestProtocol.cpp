#include "backage/protocol/Message.hpp"

#include <cstddef>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

int g_failures = 0;

void check(bool condition, std::string_view expression, int line) {
    if (!condition) {
        std::cerr << "FAILED (line " << line << "): " << expression << '\n';
        ++g_failures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

std::vector<std::byte> Bytes(std::string_view text) {
    std::vector<std::byte> bytes(text.size());
    for (std::size_t index = 0; index < text.size(); ++index) {
        bytes[index] = static_cast<std::byte>(
            static_cast<unsigned char>(text[index]));
    }
    return bytes;
}

}  // namespace

int main() {
    using namespace backage::protocol;

    CHECK(static_cast<std::uint32_t>(BackgeType::STC_VERSION_CHECK) == 1);
    CHECK(static_cast<std::uint32_t>(BackgeType::CTS_VERSION_RESPONSE) == 2);
    CHECK(static_cast<std::uint32_t>(BackgeType::CTS_HELLO) == 16);
    CHECK(static_cast<std::uint32_t>(BackgeType::CTS_ACCOUNT_COMMAND) == 64);
    CHECK(static_cast<std::uint32_t>(BackgeType::CTS_TEXT_MESSAGE) == 128);
    CHECK(static_cast<std::uint32_t>(BackgeType::CTS_IMAGE_OFFER) == 192);
    CHECK(static_cast<std::uint32_t>(BackgeType::CTS_VOICE_OFFER) == 256);
    CHECK(static_cast<std::uint32_t>(BackgeType::CTS_VIDEO_OFFER) == 320);
    CHECK(static_cast<std::uint32_t>(BackgeType::CTS_FILE_OFFER) == 512);
    CHECK(static_cast<std::uint32_t>(BackgeType::CTS_PROJECT_CREATE) == 1024);
    CHECK(static_cast<std::uint32_t>(BackgeType::CTC_FILES) == 2048);

    static_assert(sizeof(BackageHeader) == 16);
    static_assert(alignof(BackageHeader) == 16);
    static_assert(offsetof(BackageHeader, Length) == 8);

    BackageMessage hello;
    hello.Header.Type = static_cast<std::uint32_t>(BackgeType::CTS_HELLO);
    hello.Payload = Bytes("hello, Backage");

    const auto encoded = Encode(hello);
    CHECK(encoded.has_value());
    if (!encoded) {
        return 1;
    }

    CHECK(encoded->size() == kHeaderSize + hello.Payload.size());
    CHECK(std::to_integer<unsigned>(encoded->at(0)) == 0x42);
    CHECK(std::to_integer<unsigned>(encoded->at(1)) == 0x61);
    CHECK(std::to_integer<unsigned>(encoded->at(2)) == 0x6B);
    CHECK(std::to_integer<unsigned>(encoded->at(3)) == 0x43);
    CHECK(std::to_integer<unsigned>(encoded->at(4)) == 16);
    CHECK(std::to_integer<unsigned>(encoded->at(8)) == hello.Payload.size());
    CHECK(std::to_integer<unsigned>(encoded->at(9)) == 0);

    const auto decoded = Decode(*encoded);
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->Consumed == encoded->size());
        CHECK(decoded->Message.Header.Type ==
              static_cast<std::uint32_t>(BackgeType::CTS_HELLO));
        CHECK(decoded->Message.Header.Length == hello.Payload.size());
        CHECK(decoded->Message.Payload == hello.Payload);
    }

    BackageMessage empty;
    empty.Header.Type = static_cast<std::uint32_t>(BackgeType::CTS_LARGE_TEXT);
    const auto empty_encoded = Encode(empty);
    CHECK(empty_encoded.has_value());
    if (empty_encoded) {
        const auto empty_decoded = Decode(*empty_encoded);
        CHECK(empty_decoded.has_value());
        if (empty_decoded) {
            CHECK(empty_decoded->Message.Header.Type ==
                  static_cast<std::uint32_t>(BackgeType::CTS_LARGE_TEXT));
            CHECK(empty_decoded->Message.Payload.empty());
            CHECK(empty_decoded->Consumed == kHeaderSize);
        }
    }

    auto bad_magic = *encoded;
    bad_magic[0] = std::byte{0};
    const auto bad_magic_result = Decode(bad_magic);
    CHECK(!bad_magic_result.has_value());
    CHECK(bad_magic_result.error() == ErrorCode::bad_magic);

    BackageMessage welcome;
    welcome.Header.Type = static_cast<std::uint32_t>(BackgeType::STC_WELCOME);
    const auto welcome_encoded = Encode(welcome);
    CHECK(welcome_encoded.has_value());
    if (welcome_encoded) {
        CHECK(std::to_integer<unsigned>(welcome_encoded->at(0)) == 0x42);
        CHECK(std::to_integer<unsigned>(welcome_encoded->at(1)) == 0x61);
        CHECK(std::to_integer<unsigned>(welcome_encoded->at(2)) == 0x6B);
        CHECK(std::to_integer<unsigned>(welcome_encoded->at(3)) == 0x53);
        CHECK(Decode(*welcome_encoded).has_value());
    }

    auto wrong_magic_direction = *encoded;
    wrong_magic_direction[3] = std::byte{0x53};
    const auto wrong_magic_direction_result = Decode(wrong_magic_direction);
    CHECK(!wrong_magic_direction_result.has_value());
    CHECK(wrong_magic_direction_result.error() == ErrorCode::bad_magic);

    std::vector<std::byte> short_header(encoded->begin(),
                                        encoded->begin() + kHeaderSize - 1);
    const auto short_header_result = Decode(short_header);
    CHECK(!short_header_result.has_value());
    CHECK(short_header_result.error() == ErrorCode::buffer_too_small);

    std::vector<std::byte> truncated(encoded->begin(), encoded->end() - 1);
    const auto truncated_result = Decode(truncated);
    CHECK(!truncated_result.has_value());
    CHECK(truncated_result.error() == ErrorCode::truncated_payload);

    auto wrong_type = *encoded;
    wrong_type[4] = std::byte{0x55};
    const auto wrong_type_result = Decode(wrong_type);
    CHECK(!wrong_type_result.has_value());
    CHECK(wrong_type_result.error() == ErrorCode::unknown_message_type);

    BackageHeader oversized_header{};
    oversized_header.Magic = kClientMagic;
    oversized_header.Type =
        static_cast<std::uint32_t>(BackgeType::CTS_TEXT_MESSAGE);
    oversized_header.Length = kMaxPayloadSize + 1U;
    const auto oversized_bytes = EncodeHeader(oversized_header);
    const auto oversized_result = Decode(oversized_bytes);
    CHECK(!oversized_result.has_value());
    CHECK(oversized_result.error() == ErrorCode::payload_too_large);

    auto with_trailing = *encoded;
    with_trailing.push_back(std::byte{0xAA});
    const auto trailing_result = Decode(with_trailing);
    CHECK(trailing_result.has_value());
    if (trailing_result) {
        CHECK(trailing_result->Consumed == encoded->size());
        CHECK(trailing_result->Message.Payload == hello.Payload);
    }

    CHECK(ToString(BackgeType::CTS_HELLO) == "CTS_HELLO");
    CHECK(ToString(ErrorCode::bad_magic) == "bad magic");

    CHECK(!IsKnownBackgeType(0));
    CHECK(IsKnownBackgeType(1));
    CHECK(IsKnownBackgeType(2));
    CHECK(!IsKnownBackgeType(3));
    CHECK(!IsKnownBackgeType(15));
    CHECK(IsKnownBackgeType(16));
    CHECK(IsKnownBackgeType(21));
    CHECK(!IsKnownBackgeType(22));
    CHECK(IsKnownBackgeType(64));
    CHECK(IsKnownBackgeType(65));
    CHECK(!IsKnownBackgeType(66));
    CHECK(IsKnownBackgeType(128));
    CHECK(IsKnownBackgeType(133));
    CHECK(!IsKnownBackgeType(134));
    CHECK(IsKnownBackgeType(192));
    CHECK(IsKnownBackgeType(200));
    CHECK(!IsKnownBackgeType(201));
    CHECK(IsKnownBackgeType(256));
    CHECK(IsKnownBackgeType(264));
    CHECK(!IsKnownBackgeType(265));
    CHECK(IsKnownBackgeType(320));
    CHECK(IsKnownBackgeType(328));
    CHECK(!IsKnownBackgeType(329));
    CHECK(IsKnownBackgeType(512));
    CHECK(IsKnownBackgeType(535));
    CHECK(!IsKnownBackgeType(536));
    CHECK(IsKnownBackgeType(1024));
    CHECK(IsKnownBackgeType(1037));
    CHECK(!IsKnownBackgeType(1038));
    CHECK(IsKnownBackgeType(2048));
    CHECK(IsKnownBackgeType(2055));
    CHECK(IsKnownBackgeType(2065));
    CHECK(IsKnownBackgeType(2066));
    CHECK(IsKnownBackgeType(2077));
    CHECK(!IsKnownBackgeType(2078));

    if (g_failures != 0) {
        std::cerr << g_failures << " protocol check(s) failed\n";
        return 1;
    }

    std::cout << "protocol tests passed\n";
    return 0;
}
