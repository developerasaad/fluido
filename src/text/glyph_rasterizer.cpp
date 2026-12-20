// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "glyph_rasterizer.hpp"

#include "font_face.hpp"

namespace fluido::text {

const GlyphRaster* GlyphRasterizer::find(FontFace& face, FontId font,
                                        std::uint32_t glyph,
                                        std::uint32_t raster_height_px) {
    const GlyphKey key{font, glyph, raster_height_px};
    auto found = entries_.find(key);
    if (found != entries_.end()) {
        found->second.last_use = ++clock_;
        return &found->second.raster;
    }
    if (!face.set_pixel_height(raster_height_px)) {
        return nullptr;
    }
    GlyphRaster raster;
    if (!face.rasterize(glyph, raster)) {
        return nullptr;
    }
    if (entries_.size() >= kMaxEntries) {
        evict_one();
    }
    auto inserted = entries_.emplace(key, Slot{});
    inserted.first->second.raster = std::move(raster);
    inserted.first->second.last_use = ++clock_;
    return &inserted.first->second.raster;
}

void GlyphRasterizer::evict_one() {
    auto oldest = entries_.begin();
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->second.last_use < oldest->second.last_use) {
            oldest = it;
        }
    }
    if (oldest != entries_.end()) {
        entries_.erase(oldest);
    }
}

} // namespace fluido::text
