// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "unicode.hpp"

#include <algorithm>

#include <unicode/ubidi.h>
#include <unicode/ubrk.h>
#include <unicode/ustring.h>

namespace fluido::text {

namespace {

// UTF-16 image of the paragraph with the UTF-8 byte offset of every code
// unit's originating sequence. Unit u maps to the byte offset of the code
// point it belongs to (surrogate pairs share one offset).
struct Utf16Text {
    std::vector<char16_t> units;
    std::vector<std::uint32_t> unit_bytes; // parallel to units
    std::size_t bytes = 0;
};

// Decodes one UTF-8 sequence at `i`; returns the sequence length or 0 when
// the bytes are not a well-formed shortest encoding.
std::size_t decode_sequence(std::string_view text, std::size_t i) noexcept {
    const unsigned char b0 = static_cast<unsigned char>(text[i]);
    if (b0 <= 0x7F) {
        return 1;
    }
    auto continuation = [&](std::size_t at) {
        const unsigned char b = static_cast<unsigned char>(text[at]);
        return (b & 0xC0U) == 0x80U;
    };
    auto scalar = [](unsigned char b) { return static_cast<char32_t>(b); };
    if (b0 >= 0xC2 && b0 <= 0xDF) {
        if (i + 1 >= text.size() || !continuation(i + 1)) {
            return 0;
        }
        return 2;
    }
    if (b0 >= 0xE0 && b0 <= 0xEF) {
        // Reject overlongs: check the constrained second byte.
        if (b0 == 0xE0 && scalar(text[i + 1]) < 0xA0) {
            return 0;
        }
        if (b0 == 0xED && scalar(text[i + 1]) >= 0xA0) {
            return 0; // surrogate halves are invalid
        }
        if (i + 2 >= text.size() || !continuation(i + 1) ||
            !continuation(i + 2)) {
            return 0;
        }
        return 3;
    }
    if (b0 >= 0xF0 && b0 <= 0xF4) {
        if (b0 == 0xF0 && scalar(text[i + 1]) < 0x90) {
            return 0;
        }
        if (b0 == 0xF4 && scalar(text[i + 1]) > 0x8F) {
            return 0; // above U+10FFFF
        }
        if (i + 3 >= text.size() || !continuation(i + 1) ||
            !continuation(i + 2) || !continuation(i + 3)) {
            return 0;
        }
        return 4;
    }
    return 0;
}

// The payload mask of a lead byte: the bits after the continuation-count
// prefix (0x7F for ASCII, 0x1F two-byte, 0x0F three-byte, 0x07 four-byte).
unsigned char lead_payload(std::size_t length) noexcept {
    switch (length) {
    case 1:
        return 0x7FU;
    case 2:
        return 0x1FU;
    case 3:
        return 0x0FU;
    default:
        return 0x07U;
    }
}

// Decodes the scalar value of the well-formed sequence at `i` (callers
// validate with decode_sequence first).
char32_t decode_scalar(std::string_view text, std::size_t i,
                       std::size_t length) noexcept {
    char32_t cp = static_cast<char32_t>(
        static_cast<unsigned char>(text[i]) & lead_payload(length));
    for (std::size_t k = 1; k < length; ++k) {
        cp = (cp << 6) |
             (static_cast<char32_t>(
                  static_cast<unsigned char>(text[i + k])) &
              0x3FU);
    }
    return cp;
}

// Strict UTF-8 -> UTF-16 conversion with the parallel byte map.
// Returns false at the first malformed sequence, reporting its offset in
// `error_at`.
bool to_utf16(std::string_view text, Utf16Text& out,
              std::size_t& error_at) noexcept {
    out.units.clear();
    out.unit_bytes.clear();
    out.bytes = text.size();
    out.units.reserve(text.size());
    out.unit_bytes.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        const std::size_t length = decode_sequence(text, i);
        if (length == 0) {
            error_at = i;
            return false;
        }
        // The scalar value of the sequence: the lead byte's payload bits
        // and each continuation's six bits (the old loop forgot the lead
        // mask, corrupting every multi-byte code point before ICU).
        const char32_t cp = decode_scalar(text, i, length);
        if (cp <= 0xFFFF) {
            out.units.push_back(static_cast<char16_t>(cp));
            out.unit_bytes.push_back(static_cast<std::uint32_t>(i));
        } else {
            const char32_t pair = cp - 0x10000;
            out.units.push_back(
                static_cast<char16_t>(0xD800 + (pair >> 10)));
            out.units.push_back(
                static_cast<char16_t>(0xDC00 + (pair & 0x3FF)));
            out.unit_bytes.push_back(static_cast<std::uint32_t>(i));
            out.unit_bytes.push_back(static_cast<std::uint32_t>(i));
        }
        i += length;
    }
    return true;
}

} // namespace

std::size_t utf8_invalid_offset(std::string_view text) noexcept {
    Utf16Text scratch;
    std::size_t error_at = 0;
    if (to_utf16(text, scratch, error_at)) {
        return static_cast<std::size_t>(-1);
    }
    return error_at;
}

std::vector<BidiRun> bidi_logical_runs(std::string_view text,
                                        ParagraphBase base) {
    std::vector<BidiRun> runs;
    Utf16Text converted;
    std::size_t error_at = 0;
    if (!to_utf16(text, converted, error_at)) {
        return runs;
    }
    if (converted.units.empty()) {
        return runs;
    }
    const UBiDiLevel level = base == ParagraphBase::Rtl ? 1 : 0;
    const UBiDiLevel para_level = base == ParagraphBase::Auto ? UBIDI_DEFAULT_LTR
                                                             : level;
    UErrorCode status = U_ZERO_ERROR;
    UBiDi* bidi = ubidi_openSized(static_cast<int32_t>(converted.units.size()),
                                  0, &status);
    if (bidi == nullptr || U_FAILURE(status)) {
        ubidi_close(bidi);
        return runs;
    }
    ubidi_setPara(bidi, converted.units.data(),
                  static_cast<int32_t>(converted.units.size()), para_level,
                  nullptr, &status);
    if (U_FAILURE(status)) {
        ubidi_close(bidi);
        return runs;
    }
    int32_t logical = 0;
    const int32_t length = static_cast<int32_t>(converted.units.size());
    while (logical < length) {
        int32_t logical_limit = logical;
        UBiDiLevel run_level = 0;
        ubidi_getLogicalRun(bidi, logical, &logical_limit, &run_level);
        if (logical_limit <= logical) {
            break;
        }
        // Map the run's UTF-16 range onto UTF-8 byte offsets.
        const std::uint32_t start_byte =
            converted.unit_bytes[static_cast<std::size_t>(logical)];
        const std::uint32_t end_byte =
            logical_limit < length
                ? converted.unit_bytes[static_cast<std::size_t>(logical_limit)]
                : static_cast<std::uint32_t>(converted.bytes);
        if (end_byte > start_byte) {
            runs.push_back(BidiRun{start_byte, end_byte,
                                   static_cast<std::uint8_t>(run_level)});
        }
        logical = logical_limit;
    }
    ubidi_close(bidi);
    return runs;
}

std::vector<std::uint32_t> line_break_offsets(std::string_view text) {
    std::vector<std::uint32_t> offsets;
    Utf16Text converted;
    std::size_t error_at = 0;
    if (!to_utf16(text, converted, error_at)) {
        offsets.push_back(static_cast<std::uint32_t>(converted.bytes));
        return offsets;
    }
    offsets.push_back(static_cast<std::uint32_t>(converted.bytes));
    if (converted.units.empty()) {
        return offsets;
    }
    UErrorCode status = U_ZERO_ERROR;
    UBreakIterator* breaks = ubrk_open(
        UBRK_LINE, "en_US", converted.units.data(),
        static_cast<int32_t>(converted.units.size()), &status);
    if (U_FAILURE(status) || breaks == nullptr) {
        ubrk_close(breaks);
        return offsets;
    }
    for (int32_t p = ubrk_first(breaks); p != UBRK_DONE;
         p = ubrk_next(breaks)) {
        if (p == 0 || p >= static_cast<int32_t>(converted.units.size())) {
            continue;
        }
        offsets.push_back(converted.unit_bytes[static_cast<std::size_t>(p)]);
    }
    ubrk_close(breaks);
    // Keep the mandatory end break and the logical order; duplicates at
    // the same byte collapse.
    std::sort(offsets.begin(), offsets.end());
    offsets.erase(std::unique(offsets.begin(), offsets.end()), offsets.end());
    return offsets;
}

namespace {

// Shared form of the grapheme/word boundary walks: one ubrk kind over the
// UTF-16 image, mapped back to UTF-8 byte offsets. The returned list
// includes 0 and the text length.
std::vector<std::uint32_t> break_boundaries(std::string_view text,
                                            UBreakIteratorType kind) {
    std::vector<std::uint32_t> offsets;
    offsets.push_back(0);
    Utf16Text converted;
    std::size_t error_at = 0;
    if (!to_utf16(text, converted, error_at) || converted.units.empty()) {
        return offsets; // empty (or invalid) text: boundary 0 only
    }
    offsets.push_back(static_cast<std::uint32_t>(converted.bytes));
    UErrorCode status = U_ZERO_ERROR;
    UBreakIterator* breaks = ubrk_open(
        kind, "en_US", converted.units.data(),
        static_cast<int32_t>(converted.units.size()), &status);
    if (U_FAILURE(status) || breaks == nullptr) {
        ubrk_close(breaks);
        return offsets;
    }
    for (int32_t p = ubrk_first(breaks); p != UBRK_DONE;
         p = ubrk_next(breaks)) {
        if (p == 0 || p >= static_cast<int32_t>(converted.units.size())) {
            continue; // 0 and the end are already in the list
        }
        offsets.push_back(converted.unit_bytes[static_cast<std::size_t>(p)]);
    }
    ubrk_close(breaks);
    std::sort(offsets.begin(), offsets.end());
    offsets.erase(std::unique(offsets.begin(), offsets.end()), offsets.end());
    return offsets;
}

} // namespace

std::vector<std::uint32_t> grapheme_boundaries(std::string_view text) {
    return break_boundaries(text, UBRK_CHARACTER);
}

std::vector<std::uint32_t> word_boundaries(std::string_view text) {
    return break_boundaries(text, UBRK_WORD);
}

} // namespace fluido::text
