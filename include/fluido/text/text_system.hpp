// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <memory>
#include <string_view>

#include <fluido/foundation/error.hpp>

#include <fluido/text/font.hpp>
#include <fluido/text/text_layout.hpp>
#include <fluido/text/text_style.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Font discovery preferences of one TextSystem (DESIGN.txt section 5.1):
// the preferred family chain resolved in order through Fontconfig, with
// the generic sans-serif as the terminal fallback. Monospace families are
// resolved separately for the Monospace text role.
struct FontPreferences {
    // Preferred UI family chain; the first family with a usable match
    // wins. The reference preference is Inter, then Noto Sans, then the
    // generic sans-serif.
    std::string_view ui_families = "Inter,Noto Sans,sans-serif";
    std::string_view mono_families = "monospace";
};

// Face-level font metrics in logical units at one size, used for layout
// line geometry.
struct FontMetrics {
    float ascent = 0.0F;
    float descent = 0.0F;
    float line_height = 0.0F;
    // Glyph advance of the space character at the same size.
    float space_advance = 0.0F;
};

// The text service (ARCHITECTURE.txt section 6.2): owns the font
// database, font faces, shaping and the CPU glyph cache. One instance is
// owned by a Runtime and shared by its surfaces; it has no graphics or
// GPU dependency. All operations are owner-thread.
//
// Layouts are cached by the exact text, resolved style metrics,
// constraints and direction; a cache hit returns the same immutable
// payload, so repeated draws of unchanged text do not reshape. The cache
// is bounded; eviction never invalidates already-created TextLayout
// values.
class TextSystem {
public:
    FLUIDO_API static Result<std::unique_ptr<TextSystem>> create(
        const FontPreferences& preferences = {});

    TextSystem(const TextSystem&) = delete;
    TextSystem& operator=(const TextSystem&) = delete;
    FLUIDO_API ~TextSystem();

private:
    TextSystem();

public:
    // Shapes and lays out `text` (UTF-8) at the style's metrics under the
    // constraints. Invalid UTF-8, an invalid style or invalid constraints
    // fail with InvalidArgument; the text length is bounded (see the
    // implementation's kMaxTextBytes) to keep shaping bounded.
    [[nodiscard]] FLUIDO_API Result<TextLayout> layout(
        std::string_view text, const TextStyle& style,
        const TextConstraints& constraints,
        TextDirectionFlag direction = TextDirectionFlag::Ltr);

    // Face metrics at one size, for layout algorithms outside the text
    // engine (label baseline alignment). A foreign or stale font id
    // fails with InvalidHandle.
    [[nodiscard]] FLUIDO_API Result<FontMetrics> font_metrics(
        FontId font, float size);

    // Rasterized bitmap of one glyph at a raster height in device pixels;
    // the bounded CPU cache serves repeats. A stale or foreign font id
    // fails with InvalidHandle.
    [[nodiscard]] FLUIDO_API Result<GlyphRaster> rasterize_glyph(
        const GlyphKey& key);

    // Report the fixture font identity used by deterministic tests:
    // family, style and file path of the resolved default face. Returned
    // only for diagnostics; never a dependency of layout results.
    FLUIDO_API std::string default_face_identity() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido
