// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private text domain header: the bounded CPU cache of rasterized glyphs
// (ARCHITECTURE.txt section 6.2 "glyph CPU cache is text-owned"). The
// rasterizer is a plain cache keyed by GlyphKey; entries hold the bitmap
// produced by the face. Bounded by entry count with least-recently-used
// eviction; nothing here is thread-safe.

#include <cstdint>
#include <unordered_map>

#include <fluido/text/font.hpp>

namespace fluido::text {

class FontFace;

class GlyphRasterizer {
public:
    static constexpr std::size_t kMaxEntries = 512;

    // Rasterizes `glyph` at `raster_height_px` with the face (setting its
    // pixel height), or returns a cache hit. `face` must outlive the cached
    // entry's use; the cache stores the bitmap bytes, not the face.
    const GlyphRaster* find(FontFace& face, FontId font,
                            std::uint32_t glyph,
                            std::uint32_t raster_height_px);

    std::size_t size() const noexcept { return entries_.size(); }

private:
    struct Slot {
        GlyphRaster raster;
        std::uint64_t last_use = 0;
    };

    void evict_one();

    std::unordered_map<GlyphKey, Slot> entries_;
    std::uint64_t clock_ = 0;
};

} // namespace fluido::text
