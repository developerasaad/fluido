// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 4 text system tests (IMPLEMENTATION.txt 10.4): shaping and layout
// of empty text, variable width, mixed LTR/RTL content, combining and
// emoji clusters and fallback; accurate hit/caret mapping and line
// metrics; invalid UTF-8 rejection; cache identity; font metrics; glyph
// rasterization and the resource bounds. The font fixture is the
// environment's DejaVu Sans resolved through Fontconfig; the test reports
// the actual identity and asserts measured behavior, never a guessed
// font-specific baseline.

#include "test_harness.hpp"
#include "fontconfig_source.hpp"

#include <cmath>
#include <string>
#include <utility>

#include <fluido/appearance/appearance.hpp>
#include <fluido/text/font.hpp>
#include <fluido/text/text_system.hpp>

using namespace fluido;

namespace {

// The resolved Body style of a default snapshot: the same style path a
// Label consumes, so the text tests exercise the real pipeline.
const TextStyle& body_style() {
    static const AppearanceSnapshot snapshot =
        AppearanceSnapshot::resolve(AppearancePreferences{}, 1);
    static const TextStyle style = snapshot.text_style(TextRole::Body);
    return style;
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    auto created = TextSystem::create();
    if (!created.has_value()) {
        std::printf("text_tests: TextSystem creation failed: %s\n",
                    created.error().message().c_str());
        return 1;
    }
    std::unique_ptr<TextSystem> text = std::move(created.value());
    std::printf("font fixture: %s\n",
                text->default_face_identity().c_str());

    const TextStyle body = body_style();
    const TextConstraints unbounded{};

    // --- Empty text ----------------------------------------------------------
    {
        const Result<TextLayout> empty = text->layout("", body, unbounded);
        CHECK(empty.has_value());
        CHECK(empty->is_valid());
        CHECK(empty->line_count() == 1);
        CHECK(empty->glyphs().empty());
        CHECK(empty->metrics().width == 0.0F);
        CHECK(empty->metrics().height > 0.0F);
    }

    // --- Plain Latin text ------------------------------------------------------
    {
        const Result<TextLayout> simple = text->layout("Fluido", body, unbounded);
        CHECK(simple.has_value());
        CHECK(simple->line_count() == 1);
        CHECK(simple->glyphs().size() == 6);
        CHECK(simple->metrics().width > 0.0F);
        CHECK(simple->metrics().ascent > 0.0F);
        CHECK(simple->metrics().descent > 0.0F);
        // Line height is the nominal design minimum or the real metrics,
        // whichever is larger (DESIGN.txt 5.2: expand, never clip).
        CHECK(simple->metrics().height >= 20.0F);
        const LineMetrics& line = simple->line(0);
        CHECK(line.glyph_count == 6);
        CHECK(line.baseline == simple->metrics().ascent);
        CHECK(line.text_start == 0);
        CHECK(line.text_end == 6);
        // Advances are in logical units: six letters at 14 LU size span
        // tens of units, never thousands.
        CHECK(simple->metrics().width > 10.0F);
        CHECK(simple->metrics().width < 200.0F);
    }

    // --- Width-constrained wrapping ---------------------------------------------
    {
        const std::string paragraph =
            "The retained view tree records immutable frames while the "
            "runtime schedules every surface";
        const Result<TextLayout> wide =
            text->layout(paragraph, body, TextConstraints{10000.0F, 0});
        const Result<TextLayout> narrow =
            text->layout(paragraph, body, TextConstraints{120.0F, 0});
        CHECK(wide.has_value());
        CHECK(narrow.has_value());
        CHECK(wide->line_count() == 1);
        CHECK(narrow->line_count() > 1);
        CHECK(narrow->metrics().width <= 120.0F + 1.0F);
        CHECK(narrow->metrics().height >
              wide->metrics().height);
    }

    // --- Mixed LTR/RTL content ----------------------------------------------------
    {
        // latin + Hebrew + Arabic + combining mark + emoji
        const std::string mixed = "abc \xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D def "
                                 "\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A e\xCC\x81"
                                 " \xF0\x9F\x98\x80 x";
        const Result<TextLayout> layout = text->layout(mixed, body, unbounded);
        CHECK(layout.has_value());
        CHECK(layout->line_count() == 1);
        CHECK(layout->glyphs().size() >= 10);
        // The caret of byte 0 sits at the left edge; the end caret inside.
        const TextCaret start = layout->caret(0);
        CHECK(start.line == 0);
        CHECK(start.x == 0.0F);
        const TextCaret end = layout->caret(mixed.size());
        CHECK(end.x > 0.0F);
        // Hit mapping: a point near the first glyph maps to a small byte
        // offset; the point near the end maps to a large one.
        const float width = layout->metrics().width;
        const std::uint32_t at_start =
            layout->byte_at(Point{width * 0.05F, layout->metrics().ascent});
        const std::uint32_t at_end =
            layout->byte_at(Point{width * 0.95F, layout->metrics().ascent});
        CHECK(at_start < at_end);
        CHECK(at_end > 5);
    }

    // --- Combining mark forms one cluster ---------------------------------------
    {
        const Result<TextLayout> accented =
            text->layout("e\xCC\x81", body, unbounded);
        CHECK(accented.has_value());
        // "e" + U+0301 (2 bytes) shapes as one cluster: the caret stops at
        // the grapheme boundaries 0 and 3, never at the mid-character
        // byte 1 or 2.
        const TextCaret caret0 = accented->caret(0);
        const TextCaret caret_end = accented->caret(3);
        CHECK(caret0.x == 0.0F);
        CHECK(caret_end.x > 0.0F);
        // Mid-cluster bytes map to the enclosing boundary, never inside.
        const TextCaret mid = accented->caret(2);
        CHECK(mid.x == 0.0F);
    }

    // --- Fallback for uncovered scripts ------------------------------------------
    {
        // CJK: covered when a fallback face exists, the primary's missing
        // glyph mark otherwise; both produce a valid layout.
        const Result<TextLayout> cjk = text->layout("\xE6\xBC\xA2\xE5\xAD\x97",
                                                    body, unbounded);
        CHECK(cjk.has_value());
        CHECK(cjk->line_count() == 1);
        CHECK(cjk->metrics().width > 0.0F);
    }

    // --- Invalid UTF-8 rejected ----------------------------------------------------
    {
        const Result<TextLayout> invalid = text->layout("\xFF\x80", body, unbounded);
        CHECK(!invalid.has_value());
        CHECK_EQ(invalid.error().code(), ErrorCode::InvalidArgument);
        const Result<TextLayout> truncated = text->layout("ab\xE2\x80", body, unbounded);
        CHECK(!truncated.has_value());
        CHECK_EQ(truncated.error().code(), ErrorCode::InvalidArgument);
        // A valid 4-byte sequence passes.
        const Result<TextLayout> emoji =
            text->layout("\xF0\x9F\x98\x80", body, unbounded);
        CHECK(emoji.has_value());
    }

    // --- Layout cache identity ------------------------------------------------------
    {
        const Result<TextLayout> first = text->layout("cached", body, unbounded);
        const Result<TextLayout> second = text->layout("cached", body, unbounded);
        CHECK(first.has_value());
        CHECK(second.has_value());
        CHECK(first.value() == second.value()); // same immutable payload
        const Result<TextLayout> other = text->layout("different", body, unbounded);
        CHECK(other.has_value());
        CHECK(first.value() != other.value());
        // Different constraints produce different payloads.
        const Result<TextLayout> wrapped =
            text->layout("cached", body, TextConstraints{5.0F, 0});
        CHECK(wrapped.has_value());
        CHECK(first.value() != wrapped.value());
    }

    // --- Font metrics ------------------------------------------------------------------
    {
        // The layout exposes its glyph records' font identity; metrics
        // come back through the same face.
        const Result<TextLayout> probe = text->layout("M", body, unbounded);
        CHECK(probe.has_value());
        CHECK(probe->glyphs().size() == 1);
        const FontId font = probe->glyphs()[0].font;
        CHECK(font.is_valid());
        const Result<FontMetrics> metrics = text->font_metrics(font, 14.0F);
        CHECK(metrics.has_value());
        CHECK(metrics->ascent > 0.0F);
        CHECK(metrics->descent > 0.0F);
        CHECK(metrics->line_height >= metrics->ascent - metrics->descent);
        const Result<FontMetrics> scaled = text->font_metrics(font, 28.0F);
        CHECK(scaled.has_value());
        CHECK(scaled->ascent > metrics->ascent);
        // A stale font id fails checked lookup.
        const Result<FontMetrics> stale =
            text->font_metrics(FontId{9999, 9999}, 14.0F);
        CHECK(!stale.has_value());
        CHECK_EQ(stale.error().code(), ErrorCode::InvalidHandle);
    }

    // --- Glyph rasterization --------------------------------------------------------------
    {
        const Result<TextLayout> probe = text->layout("F", body, unbounded);
        CHECK(probe.has_value());
        const GlyphPlacement& glyph = probe->glyphs()[0];
        const GlyphKey key{glyph.font, glyph.glyph, 20};
        const Result<GlyphRaster> raster = text->rasterize_glyph(key);
        CHECK(raster.has_value());
        CHECK(raster->extent.width > 0);
        CHECK(raster->extent.height > 0);
        CHECK(raster->bytes.size() ==
              std::size_t(raster->extent.width) * raster->extent.height * 4);
        // Rasterized at 20 device pixels: the bitmap is tens of pixels,
        // not thousands.
        CHECK(raster->extent.width < 200);
        CHECK(raster->extent.height < 200);
        // A different raster height is a distinct cache entry and works.
        const GlyphKey bigger{glyph.font, glyph.glyph, 40};
        const Result<GlyphRaster> larger = text->rasterize_glyph(bigger);
        CHECK(larger.has_value());
        CHECK(larger->extent.width >= raster->extent.width);
        // The cache is bounded: filling it with distinct keys still works.
        for (std::uint32_t i = 0; i < 600; ++i) {
            const GlyphKey varied{glyph.font, glyph.glyph, 8 + (i % 600)};
            const Result<GlyphRaster> cycled = text->rasterize_glyph(varied);
            CHECK(cycled.has_value());
        }
    }

    // --- Text scale -------------------------------------------------------------------------
    {
        const TextStyle scaled = body.scaled(2.0F);
        const Result<TextLayout> regular = text->layout("Fluido", body, unbounded);
        const Result<TextLayout> large = text->layout("Fluido", scaled, unbounded);
        CHECK(regular.has_value());
        CHECK(large.has_value());
        CHECK(large->metrics().height > regular->metrics().height);
        CHECK(large->metrics().width > regular->metrics().width);
    }

    // --- Resource lifetime bounds ---------------------------------------------------------
    {
        // Many distinct layouts cycle through the bounded cache without
        // growth issues; the earlier payloads stay valid values.
        std::vector<TextLayout> keep;
        for (int i = 0; i < 40; ++i) {
            const std::string content = "cycle " + std::to_string(i);
            const Result<TextLayout> one =
                text->layout(content, body, unbounded);
            CHECK(one.has_value());
            if (i % 4 == 0) {
                keep.push_back(one.value());
            }
        }
        CHECK(keep.front().is_valid());
        CHECK(keep.back().is_valid());
    }

    // The embedding process finalizes the shared font state after the last
    // text system is gone (Fontconfig's global state is process-owned).
    text::finalize_process_fonts();
    return ::fluido::test::summary("text_tests");
}
