#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace backage::protocol {

// Wire IDs are grouped by purpose.  Direction prefixes are:
//   STC = Server To Client
//   CTS = Client To Server
//   CTC = Client To Client
//
//    0       reserved
//    1..15   version negotiation
//    16..63  common connection/control
//    64..127 account
//    128..191 text
//    192..255 image
//    256..319 voice
//    320..383 video
//    384..511 reserved operation range
//    512..1023 file
//    1024..2047 project
//    2048..    client-to-client
enum class BackgeType : std::uint32_t {
    Reserved = 0,

    STC_VERSION_CHECK = 1,
    CTS_VERSION_RESPONSE = 2,
    // 3..15 reserved for future version negotiation

    CTS_HELLO = 16,
    STC_WELCOME = 17,
    CTS_PING = 18,
    STC_PONG = 19,
    STC_ERROR = 20,
    CTS_ERROR = 21,
    // 22..63 reserved common control

    CTS_ACCOUNT_COMMAND = 64,
    STC_ACCOUNT_RESPONSE = 65,
    // 66..127 reserved account operations

    CTS_TEXT_MESSAGE = 128,
    STC_TEXT_MESSAGE = 129,
    CTS_TEXT_ACK = 130,
    STC_TEXT_ACK = 131,
    CTS_LARGE_TEXT = 132,
    STC_LARGE_TEXT = 133,
    // 134..191 reserved text operations

    CTS_IMAGE_OFFER = 192,
    STC_IMAGE_ACCEPT = 193,
    STC_IMAGE_REJECT = 194,
    CTS_IMAGE_CANCEL = 195,
    STC_IMAGE_CANCEL_ACK = 196,
    CTS_IMAGE_DATA = 197,
    STC_IMAGE_DATA = 198,
    CTS_IMAGE_ACK = 199,
    STC_IMAGE_ACK = 200,
    // 201..255 reserved image operations

    CTS_VOICE_OFFER = 256,
    STC_VOICE_ACCEPT = 257,
    STC_VOICE_REJECT = 258,
    CTS_VOICE_CANCEL = 259,
    STC_VOICE_CANCEL_ACK = 260,
    CTS_VOICE_DATA = 261,
    STC_VOICE_DATA = 262,
    CTS_VOICE_ACK = 263,
    STC_VOICE_ACK = 264,
    // 265..319 reserved voice operations

    CTS_VIDEO_OFFER = 320,
    STC_VIDEO_ACCEPT = 321,
    STC_VIDEO_REJECT = 322,
    CTS_VIDEO_CANCEL = 323,
    STC_VIDEO_CANCEL_ACK = 324,
    CTS_VIDEO_DATA = 325,
    STC_VIDEO_DATA = 326,
    CTS_VIDEO_ACK = 327,
    STC_VIDEO_ACK = 328,
    // 329..511 reserved media/operation range

    CTS_FILE_OFFER = 512,
    STC_FILE_ACCEPT = 513,
    STC_FILE_REJECT = 514,
    CTS_FILE_CANCEL = 515,
    STC_FILE_CANCEL_ACK = 516,
    CTS_FILE_HEAD = 517,
    STC_FILE_HEAD_ACK = 518,
    CTS_FILE_TAIL = 519,
    STC_FILE_TAIL_ACK = 520,
    CTS_FILE_CHUNK_ACK = 521,
    STC_FILE_CHUNK_ACK = 522,
    STC_FILE_ERROR = 523,
    CTS_FILE_DIRECTORY = 524,
    STC_FILE_DIRECTORY = 525,
    CTS_FILE_REQUEST = 526,
    STC_FILE_REQUEST_RESPONSE = 527,
    STC_FILE_HEAD = 528,
    CTS_FILE_HEAD_ACK = 529,
    STC_FILE_TAIL = 530,
    CTS_FILE_TAIL_ACK = 531,
    STC_FILE_CANCEL = 532,
    CTS_FILE_CANCEL_ACK = 533,
    CTS_FILE_DATA = 534,
    STC_FILE_DATA = 535,
    // 536..1023 reserved file operations

    CTS_PROJECT_CREATE = 1024,
    STC_PROJECT_CREATE_RESPONSE = 1025,
    CTS_PROJECT_DELETE = 1026,
    STC_PROJECT_DELETE_RESPONSE = 1027,
    CTS_PROJECT_DOWNLOAD = 1028,
    STC_PROJECT_DOWNLOAD_RESPONSE = 1029,
    CTS_PROJECT_SYNC = 1030,
    STC_PROJECT_SYNC_RESPONSE = 1031,
    CTS_PROJECT_PULL = 1032,
    STC_PROJECT_PULL_RESPONSE = 1033,
    CTS_PROJECT_PUSH = 1034,
    STC_PROJECT_PUSH_RESPONSE = 1035,
    CTS_PROJECT_DATA = 1036,
    STC_PROJECT_DATA = 1037,
    // 1038..2047 reserved project operations

    CTC_FILES = 2048,
    CTC_FILE_ACCEPT = 2049,
    CTC_FILE_CANCEL = 2050,
    CTC_TEXT = 2051,
    CTC_IMAGE = 2052,
    CTC_VOICE = 2053,
    CTC_VIDEO = 2054,
    CTC_PROJECT = 2055,
    CTC_CONNECTION_HELLO = 2056,
    CTC_FILE_OFFER = 2057,
    CTC_FILE_ACCEPT_RESULT = 2058,
    CTC_FILE_REJECT = 2059,
    CTC_FILE_BEGIN = 2060,
    CTC_FILE_CHUNK = 2061,
    CTC_FILE_END = 2062,
    CTC_FILE_HASH = 2063,
    CTC_FILE_COMPLETE = 2064,
    CTC_FILE_ERROR = 2065,
    CTC_DIRECTORY_OFFER = 2066,
    CTC_DIRECTORY_ACCEPT = 2067,
    CTC_DIRECTORY_ENTRY = 2068,
    CTC_DIRECTORY_MANIFEST_END = 2069,
    CTC_DIRECTORY_MANIFEST_ACK = 2070,
    CTC_DIRECTORY_FILE_BEGIN = 2071,
    CTC_DIRECTORY_FILE_CHUNK = 2072,
    CTC_DIRECTORY_FILE_END = 2073,
    CTC_DIRECTORY_FILE_ACK = 2074,
    CTC_DIRECTORY_END = 2075,
    CTC_DIRECTORY_COMPLETE = 2076,
    CTC_DIRECTORY_ERROR = 2077,
};

inline constexpr std::size_t kFileChunkSize{64U * 1024U};

[[nodiscard]] bool IsKnownBackgeType(std::uint32_t value) noexcept;
[[nodiscard]] std::string_view ToString(BackgeType type) noexcept;

}  // namespace backage::protocol
