// Small UTF-8 decoding helpers shared by the text engine.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace fluido::text::utf8 {

struct Codepoint {
    std::uint32_t cp = 0;
    std::size_t len = 1;  // bytes consumed (1 when invalid)
};

inline Codepoint decode(std::string_view s, std::size_t at) {
    const unsigned char c = at < s.size() ? static_cast<unsigned char>(s[at]) : 0;
    if (c < 0x80) return {c, 1};
    if ((c >> 5) == 0x6 && at + 1 < s.size()) {
        return {(static_cast<std::uint32_t>(c & 0x1F) << 6)
                    | (static_cast<unsigned char>(s[at + 1]) & 0x3F),
                2};
    }
    if ((c >> 4) == 0xE && at + 2 < s.size()) {
        return {(static_cast<std::uint32_t>(c & 0x0F) << 12)
                    | (static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + 1]) & 0x3F) << 6)
                    | (static_cast<unsigned char>(s[at + 2]) & 0x3F),
                3};
    }
    if ((c >> 3) == 0x1E && at + 3 < s.size()) {
        return {(static_cast<std::uint32_t>(c & 0x07) << 18)
                    | (static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + 1]) & 0x3F) << 12)
                    | (static_cast<std::uint32_t>(static_cast<unsigned char>(s[at + 2]) & 0x3F) << 6)
                    | (static_cast<unsigned char>(s[at + 3]) & 0x3F),
                4};
    }
    return {0xFFFD, 1};
}

/// The codepoint ending at byte `end` (exclusive); returns its start offset.
inline std::pair<std::uint32_t, std::size_t> decode_before(std::string_view s, std::size_t end) {
    if (end == 0) return {0, 0};
    std::size_t start = end - 1;
    while (start > 0 && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80) --start;
    const Codepoint c = decode(s, start);
    if (start + c.len != end && start + 1 == end) {
        // A continuation byte cut in the middle: treat as one byte.
        return {0xFFFD, end - 1};
    }
    return {c.cp, start};
}

/// Encodes into `out`; returns the byte count.
inline std::size_t encode(std::uint32_t cp, char* out) {
    if (cp < 0x80) {
        out[0] = static_cast<char>(cp);
        return 1;
    }
    if (cp < 0x800) {
        out[0] = static_cast<char>(0xC0 | (cp >> 6));
        out[1] = static_cast<char>(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = static_cast<char>(0xE0 | (cp >> 12));
        out[1] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out[2] = static_cast<char>(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = static_cast<char>(0xF0 | (cp >> 18));
    out[1] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out[2] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out[3] = static_cast<char>(0x80 | (cp & 0x3F));
    return 4;
}

}  // namespace fluido::text::utf8
