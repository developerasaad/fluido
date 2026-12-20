// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include <fluido/foundation/error.hpp>
#include <fluido/foundation/geometry.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Stable identity of one font face entry of a TextSystem's font database.
// Slot 0 is never issued; generations count from one. The identity is
// valid only within the TextSystem that issued it and is checked at every
// lookup; a stale or foreign id fails the lookup.
struct FontId {
    std::uint32_t slot = 0;
    std::uint32_t generation = 0;

    constexpr bool is_valid() const noexcept { return slot != 0; }

    friend constexpr bool operator==(const FontId& a, const FontId& b) noexcept {
        return a.slot == b.slot && a.generation == b.generation;
    }
    friend constexpr bool operator!=(const FontId& a, const FontId& b) noexcept {
        return !(a == b);
    }
    friend constexpr bool operator<(const FontId& a, const FontId& b) noexcept {
        return a.slot != b.slot ? a.slot < b.slot : a.generation < b.generation;
    }
};

} // namespace fluido

// Standard-library customization points for the text identity types,
// allowed because the specializations depend on program-defined types.
namespace std {
template <>
struct hash<fluido::FontId> {
    std::size_t operator()(const fluido::FontId& id) const noexcept {
        return std::hash<std::uint64_t>{}(
            (std::uint64_t(id.slot) << 32) | std::uint64_t(id.generation));
    }
};
} // namespace std

namespace fluido {
// Key of one rasterized glyph in the text-owned CPU glyph cache
// (ARCHITECTURE.txt section 6.2): the face, the glyph index, and the
// raster height in device pixels. The render mode of this phase is
// grayscale antialiasing plus FreeType-rendered color glyphs; no
// per-position subpixel variants are stored.
struct GlyphKey {
    FontId font{};
    std::uint32_t glyph = 0;
    std::uint32_t raster_height_px = 0;

    friend constexpr bool operator==(const GlyphKey& a,
                                     const GlyphKey& b) noexcept {
        return a.font == b.font && a.glyph == b.glyph &&
               a.raster_height_px == b.raster_height_px;
    }
    friend constexpr bool operator!=(const GlyphKey& a,
                                     const GlyphKey& b) noexcept {
        return !(a == b);
    }
};

} // namespace fluido

namespace std {
template <>
struct hash<fluido::GlyphKey> {
    std::size_t operator()(const fluido::GlyphKey& key) const noexcept {
        std::size_t value = std::hash<fluido::FontId>{}(key.font);
        value = value * 31U + std::hash<std::uint32_t>{}(key.glyph);
        value = value * 31U +
                std::hash<std::uint32_t>{}(key.raster_height_px);
        return value;
    }
};
} // namespace std

namespace fluido {

// One rasterized glyph bitmap produced by the text domain for the graphics
// glyph atlas. `bytes` holds premultiplied RGBA texels (color glyphs) or
// coverage replicated to all four channels (grayscale glyphs, texel value
// equal to alpha), row-major, top-down, tightly packed; `extent` gives the
// bitmap size and `bearing` the bitmap origin relative to the glyph's pen
// position in device pixels (x right, y up as FreeType reports it).
struct GlyphRaster {
    PixelSize extent{};
    float bearing_x_px = 0.0F;
    float bearing_y_px = 0.0F;
    std::vector<std::byte> bytes{};

    bool is_empty() const noexcept { return extent.is_empty(); }
};

} // namespace fluido
