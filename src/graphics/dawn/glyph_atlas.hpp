// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend header: the glyph atlas (IMPLEMENTATION.txt 10.1).
// Pages are fixed-size RGBA8 textures packed shelf-wise with rasterized
// glyph bitmaps from the frame's TextSystem lease; entries are keyed by
// GlyphKey and evicted only when their last-use submission has completed
// GPU work. Pages are bounded; a full, un-evictable page set grows one
// page at a time up to the hard cap, and overflow beyond it fails the
// render rather than growing without bound.

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "handles.hpp"
#include "pipelines.hpp"

#include <fluido/foundation/geometry.hpp>
#include <fluido/text/font.hpp>

namespace fluido {
class TextSystem;
}

namespace fluido::graphics::dawn_backend {

class GlyphAtlas {
public:
    static constexpr std::uint32_t kPageSize = 512;
    static constexpr std::size_t kPageBudget = 8;
    static constexpr std::size_t kMaxPages = 16;

    // One stored glyph: its page and pixel rect, the raster extent and
    // the bearing relative to the pen in device pixels (x right, y up as
    // FreeType reports).
    struct Entry {
        std::size_t page = 0;
        std::uint32_t x = 0;
        std::uint32_t y = 0;
        PixelSize extent{};
        float bearing_x_px = 0.0F;
        float bearing_y_px = 0.0F;
        std::uint64_t last_use = 0;
    };

    GlyphAtlas() = default;

    // Returns the glyph's entry, rasterizing and uploading it through the
    // frame's TextSystem lease when absent. A rasterization failure
    // returns nullptr (the caller fails the render).
    const Entry* ensure(const GlyphKey& key, TextSystem& text,
                        WGPUDevice device, WGPUQueue queue,
                        const Pipelines& pipelines);

    // Bind group of one page's texture (created lazily; the encoder binds
    // it for the glyph draws of that page).
    WGPUBindGroup page_group(std::size_t page, WGPUDevice device,
                             const Pipelines& pipelines) const;

    // Records which submissions have completed GPU work; only entries
    // whose last use is at or below `completed` may be evicted.
    void advance_completed(std::uint64_t completed);

    std::size_t page_count() const noexcept { return pages_.size(); }

private:
    struct Page {
        TextureHandle texture;
        TextureViewHandle view;
        mutable BindGroupHandle group; // created lazily per sampler
        // Shelf allocator state.
        std::uint32_t row_y = 0;
        std::uint32_t row_height = 0;
        std::uint32_t cursor_x = 0;
    };

    bool allocate(std::uint32_t width, std::uint32_t height,
                  WGPUDevice device, std::size_t& page, std::uint32_t& x,
                  std::uint32_t& y);
    void reclaim_page(std::size_t page);

    std::vector<Page> pages_;
    std::unordered_map<GlyphKey, Entry> entries_;
    std::uint64_t clock_ = 0;
    std::uint64_t completed_ = 0;
};

} // namespace fluido::graphics::dawn_backend
