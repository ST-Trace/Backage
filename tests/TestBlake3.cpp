#include <blake3.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>

namespace {

std::array<std::uint8_t, BLAKE3_OUT_LEN>
HashChunked(std::string_view input, std::size_t chunk_size) {
    blake3_hasher hasher;
    blake3_hasher_init(&hasher);
    for (std::size_t offset = 0; offset < input.size(); offset += chunk_size) {
        const std::size_t length =
            std::min(chunk_size, input.size() - offset);
        blake3_hasher_update(&hasher, input.data() + offset, length);
    }
    std::array<std::uint8_t, BLAKE3_OUT_LEN> digest{};
    blake3_hasher_finalize(&hasher, digest.data(), digest.size());
    return digest;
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

}  // namespace

int main() {
    const auto empty = HashChunked("", 1);
    const auto abc = HashChunked("abc", 1);

    const std::string empty_hex =
        "af1349b9f5f9a1a6a0404dea36dcc9499bcb25c9adc112b7cc9a93cae41f3262";
    const std::string abc_hex =
        "6437b3ac38465133ffb63b75273a8db548c558465d79db03fd359c6cd5bd9d85";

    if (Hex(empty) != empty_hex || Hex(abc) != abc_hex) {
        std::cerr << "BLAKE3 known-vector mismatch\n"
                  << "empty: " << Hex(empty) << '\n'
                  << "abc:   " << Hex(abc) << '\n';
        return 1;
    }

    std::cout << "BLAKE3 portable C tests passed\n";
    return 0;
}
