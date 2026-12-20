// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <fluido/foundation/geometry.hpp>
#include <fluido/text/font.hpp>
#include <fluido/text/text_style.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

class TextSystem;

namespace text {
struct LayoutFactory; // private-domain construction helper (src/text)
}

// Paragraph direction of one layout; the caller resolves it from the
// effective appearance/locale and the text system lays the paragraph out
// on that base level.
enum class TextDirectionFlag : std::uint8_t {
    Ltr,
    Rtl,
};

// Layout constraints of one TextSystem::layout call. A positive
// max_width wraps the text to lines; a nonpositive width lays out one
// unbounded line. Truncation policy is the caller's explicit choice;
// this phase's Label either wraps under a width or reports overflow.
struct TextConstraints {
    // Maximum line width in logical units; <= 0 means unbounded.
    float max_width = 0.0F;
    // Hard maximum line count; 0 means no limit. Lines beyond the limit
    // are dropped, not clipped mid-glyph.
    std::uint32_t max_lines = 0;

    bool is_valid() const noexcept {
        return max_width >= 0.0F && max_width == max_width;
    }
};

// One placed glyph of a layout: the raster key fields, its position
// relative to the layout origin (logical units, baseline-relative y) and
// the font size the layout used for it (logical units).
struct GlyphPlacement {
    FontId font{};
    std::uint32_t glyph = 0;
    float font_size = 0.0F;
    Point position{};
    // Byte offset of the source cluster this glyph belongs to.
    std::uint32_t cluster = 0;
};

// Line metrics in logical units. `baseline` is the y position of the
// line's baseline relative to the layout origin; height is the line's
// occupied vertical extent; width the advance width actually drawn
// (excluding trailing whitespace).
struct LineMetrics {
    std::uint32_t first_glyph = 0;
    std::uint32_t glyph_count = 0;
    float baseline = 0.0F;
    float height = 0.0F;
    float width = 0.0F;
    // Byte range of the source text placed on this line.
    std::uint32_t text_start = 0;
    std::uint32_t text_end = 0;
};

// Overall layout metrics in logical units.
struct TextLayoutMetrics {
    float width = 0.0F;
    float height = 0.0F;
    float ascent = 0.0F;
    float descent = 0.0F;
    float line_gap = 0.0F;
};

// Caret/anchor result of a byte offset mapped into the layout: the line
// the offset's cluster sits on and the x position of its left edge
// (logical units relative to the layout origin).
struct TextCaret {
    std::uint32_t line = 0;
    float x = 0.0F;
};

// The immutable result of shaping and laying out one piece of text
// (ARCHITECTURE.txt section 6.2): lines, glyph placements, cluster
// relationships, direction and metrics. A TextLayout is a value: copies
// share the immutable payload, so the renderer's scene diff can compare
// two draws of the same layout by payload identity.
class TextLayout {
public:
    FLUIDO_API TextLayout();
    FLUIDO_API TextLayout(const TextLayout&);
    FLUIDO_API TextLayout& operator=(const TextLayout&);
    FLUIDO_API TextLayout(TextLayout&&) noexcept;
    FLUIDO_API TextLayout& operator=(TextLayout&&) noexcept;
    FLUIDO_API ~TextLayout();

    FLUIDO_API bool is_valid() const noexcept;

    // Overall metrics and glyph/line access.
    FLUIDO_API const TextLayoutMetrics& metrics() const noexcept;
    FLUIDO_API std::uint32_t line_count() const noexcept;
    FLUIDO_API const LineMetrics& line(std::uint32_t index) const noexcept;
    FLUIDO_API const std::vector<GlyphPlacement>& glyphs() const noexcept;

    // Byte length of the source text placed by the layout.
    FLUIDO_API std::uint32_t text_length() const noexcept;

    // Mapping of a byte offset to its caret position. Offsets must fall on
    // cluster boundaries of the placed text; out-of-range offsets clamp to
    // the closest end. Interactive caret movement additionally validates
    // grapheme boundaries (editing, Phase 5).
    FLUIDO_API TextCaret caret(std::uint32_t byte_offset) const noexcept;

    // Hit test: the byte offset of the cluster whose glyph covers `point`
    // (layout-local coordinates). The nearest cluster boundary on the
    // point's line wins; a point above/below all lines maps to the closest
    // line's end.
    FLUIDO_API std::uint32_t byte_at(const Point& point) const noexcept;

    // Paragraph direction the layout was produced for.
    FLUIDO_API TextDirectionFlag direction() const noexcept;

    // Equality is payload identity: two layouts of the same text, style,
    // constraints and font generation share one immutable payload.
    friend FLUIDO_API bool operator==(const TextLayout& a,
                                      const TextLayout& b) noexcept;
    friend FLUIDO_API bool operator!=(const TextLayout& a,
                                      const TextLayout& b) noexcept;

private:
    friend class TextSystem;
    friend struct text::LayoutFactory;
    struct Impl;
    std::shared_ptr<const Impl> impl_;
    explicit TextLayout(std::shared_ptr<const Impl>&& payload) noexcept;
};

} // namespace fluido
