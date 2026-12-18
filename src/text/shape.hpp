#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "font_system.hpp"

namespace fluido::text {

struct ShapeGlyph {
    /// Byte range of the cluster in the paragraph.
    std::size_t start = 0;
    std::size_t end = 0;
    /// Advances and offsets in em fractions of the face.
    float x_advance = 0.0f;
    float y_advance = 0.0f;
    float x_offset = 0.0f;
    float y_offset = 0.0f;
    /// Em fraction metrics of the face.
    float ascent = 0.0f;
    float descent = 0.0f;
    std::uint32_t face = 0;
    std::uint16_t weight = 400;
    std::uint16_t glyph = 0;
    /// Bidi embedding level.
    std::uint8_t level = 0;

    float width(float font_size) const { return font_size * x_advance; }
};

struct ShapeWord {
    bool blank = false;
    std::vector<ShapeGlyph> glyphs;

    float width(float font_size) const;
};

struct ShapeSpan {
    std::uint8_t level = 0;
    std::vector<ShapeWord> words;
};

struct LayoutGlyph {
    std::size_t start = 0;
    std::size_t end = 0;
    float font_size = 0.0f;
    std::uint32_t face = 0;
    std::uint16_t glyph = 0;
    std::uint16_t weight = 400;
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    std::uint8_t level = 0;
    float x_offset = 0.0f;
    float y_offset = 0.0f;
};

struct LayoutLine {
    float w = 0.0f;
    float max_ascent = 0.0f;
    float max_descent = 0.0f;
    std::vector<LayoutGlyph> glyphs;
};

enum class Wrap { None, WordOrGlyph };
enum class LayoutAlign { Left, Center, Right };

/// One paragraph of uniform attributes, laid out at a pixel font size.
struct ShapeRequest {
    std::string_view text;
    std::string_view family;
    std::uint16_t weight = 400;
    float font_size = 16.0f;
    std::optional<float> width;
    Wrap wrap = Wrap::WordOrGlyph;
    std::optional<LayoutAlign> align;
};

/// Shapes and lays out paragraphs. Owns the font database the text engine
/// shares with the rest of the app.
class Shaper {
  public:
    FontDatabase db;

    /// The whole Buffer::set_text + shape + layout path for one paragraph.
    std::vector<LayoutLine> layout_paragraph(const ShapeRequest& request);

  private:
    friend struct ShaperAccess;

    std::vector<ShapeSpan> build_spans(
        std::string_view text,
        std::string_view family,
        std::uint16_t weight);
    std::vector<LayoutLine> layout_spans(
        const std::vector<ShapeSpan>& spans,
        bool rtl,
        float font_size,
        std::optional<float> width,
        Wrap wrap,
        std::optional<LayoutAlign> align);
    void shape_run(
        std::vector<ShapeGlyph>& glyphs,
        std::string_view text,
        std::size_t start_run,
        std::size_t end_run,
        bool span_rtl,
        std::string_view family,
        std::uint16_t weight);
    std::vector<ShapeGlyph> shape_fallback(
        std::uint32_t face_id,
        Face* face,
        std::string_view run,
        std::size_t run_start,
        bool span_rtl,
        std::uint16_t weight,
        std::vector<std::size_t>& missing);
    bool ligature_probe(
        std::uint32_t before_cp,
        std::uint32_t after_cp,
        std::string_view family,
        std::uint16_t weight);
};

}  // namespace fluido::text
