// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private text domain header: the Unicode seam over ICU. The layout
// algorithm works on UTF-8 byte offsets; this unit supplies strict UTF-8
// validation, bidirectional logical runs with embedding levels
// (ubidi_getLogicalRun) and line-break opportunities (ubrk UBRK_LINE).
// ICU details stay behind these declarations.

#include <cstdint>
#include <string_view>
#include <vector>

namespace fluido::text {

// One directional run in logical order: the byte range of the run and its
// embedding level (even = LTR, odd = RTL relative to the base level).
struct BidiRun {
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::uint8_t level = 0;

    bool is_rtl() const noexcept { return (level & 1U) != 0; }
};

// Paragraph base level implied by the first strong character, resolved by
// ICU when the caller passes the neutral default.
enum class ParagraphBase {
    Auto,
    Ltr,
    Rtl,
};

// Strict UTF-8 validation. Returns the first invalid byte offset, or
// npos when the whole input is well-formed. Accepts only the shortest
// encoding of every scalar value, rejects surrogates and values above
// U+10FFFF.
std::size_t utf8_invalid_offset(std::string_view text) noexcept;

// Logical bidi runs of one paragraph with the given base level. The runs
// cover the whole text, are disjoint and ordered; an empty text yields no
// runs. Invalid UTF-8 returns an empty vector (the caller validates first).
std::vector<BidiRun> bidi_logical_runs(std::string_view text,
                                        ParagraphBase base);

// Line-break opportunities of the text as UTF-8 byte offsets, in logical
// order, each after the breakable position. The final text length is
// included as the mandatory last break. Trailing whitespace of a line may
// precede the reported offset; wrapping decisions stay with the layout.
std::vector<std::uint32_t> line_break_offsets(std::string_view text);

// Grapheme-cluster boundaries (UAX #29 extended grapheme clusters) as
// ascending UTF-8 byte offsets including 0 and the text length. Editing
// caret positions, selection edges and deletion units are grapheme
// boundaries. Empty text yields {0}. Invalid UTF-8 yields {0, length}.
std::vector<std::uint32_t> grapheme_boundaries(std::string_view text);

// Word boundaries of the text as ascending UTF-8 byte offsets including 0
// and the text length (the boundary positions ICU's word break iterator
// reports; a word navigation step moves to the next boundary in the
// requested direction). Empty text yields {0}. Invalid UTF-8 yields
// {0, length}.
std::vector<std::uint32_t> word_boundaries(std::string_view text);

} // namespace fluido::text
