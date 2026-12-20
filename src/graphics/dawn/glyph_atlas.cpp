// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "glyph_atlas.hpp"

#include <cstring>
#include <string_view>

#include <fluido/foundation/error.hpp>
#include <fluido/text/text_system.hpp>

namespace fluido::graphics::dawn_backend {

const GlyphAtlas::Entry* GlyphAtlas::ensure(const GlyphKey& key,
                                            TextSystem& text,
                                            WGPUDevice device,
                                            WGPUQueue queue,
                                            const Pipelines& pipelines) {
    const auto found = entries_.find(key);
    if (found != entries_.end()) {
        found->second.last_use = ++clock_;
        return &found->second;
    }
    Result<GlyphRaster> raster = text.rasterize_glyph(key);
    if (!raster.has_value()) {
        return nullptr;
    }
    if (raster->extent.width > kPageSize || raster->extent.height > kPageSize) {
        // A single glyph larger than a page cannot be stored; the raster
        // contract bounds sizes, so this is a hard failure.
        return nullptr;
    }
    std::size_t page = 0;
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    if (!allocate(raster->extent.width, raster->extent.height, device, page,
                  x, y)) {
        return nullptr;
    }

    // The glyph bitmap rows are tightly packed RGBA (4-byte texels), so
    // the upload needs no staged pitch.
    WGPUTexelCopyTextureInfo destination{};
    destination.texture = pages_[page].texture.get();
    destination.mipLevel = 0;
    destination.origin = {x, y, 0};
    destination.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferLayout layout{};
    layout.offset = 0;
    layout.bytesPerRow = raster->extent.width * 4;
    layout.rowsPerImage = raster->extent.height;
    const WGPUExtent3D write_size{raster->extent.width,
                                  raster->extent.height, 1};
    wgpuQueueWriteTexture(queue, &destination, raster->bytes.data(),
                          raster->bytes.size(), &layout, &write_size);

    Entry entry;
    entry.page = page;
    entry.x = x;
    entry.y = y;
    entry.extent = raster->extent;
    entry.bearing_x_px = raster->bearing_x_px;
    entry.bearing_y_px = raster->bearing_y_px;
    entry.last_use = ++clock_;
    const auto inserted = entries_.emplace(key, entry);
    (void)pipelines; // the page bind group is created lazily at bind time
    return &inserted.first->second;
}

WGPUBindGroup GlyphAtlas::page_group(std::size_t page, WGPUDevice device,
                                     const Pipelines& pipelines) const {
    if (page >= pages_.size()) {
        return nullptr;
    }
    const Page& storage = pages_[page];
    if (!storage.group) {
        storage.group = pipelines.make_source_group(
            device, storage.view.get(), pipelines.nearest_sampler());
    }
    return storage.group.get();
}

void GlyphAtlas::advance_completed(std::uint64_t completed) {
    if (completed <= completed_) {
        return;
    }
    completed_ = completed;
}

bool GlyphAtlas::allocate(std::uint32_t width, std::uint32_t height,
                           WGPUDevice device, std::size_t& page,
                           std::uint32_t& x, std::uint32_t& y) {
    for (std::size_t index = 0; index < pages_.size(); ++index) {
        const Page& candidate = pages_[index];
        const bool fits_row = candidate.cursor_x + width <= kPageSize &&
                              height <= candidate.row_height;
        const bool fits_new_row =
            candidate.row_y + candidate.row_height + height <= kPageSize;
        if (fits_row || fits_new_row) {
            if (fits_row) {
                x = candidate.cursor_x;
                y = candidate.row_y;
                pages_[index].cursor_x += width;
            } else {
                pages_[index].row_y += candidate.row_height;
                pages_[index].row_height = height;
                pages_[index].cursor_x = width;
                x = 0;
                y = pages_[index].row_y;
            }
            page = index;
            return true;
        }
    }
    // Every existing page is full: try to reclaim one whose glyphs have
    // all completed GPU work, else add a page up to the budget and then
    // the hard cap.
    std::size_t victim = pages_.size();
    std::uint64_t oldest = ~std::uint64_t{0};
    for (std::size_t index = 0; index < pages_.size(); ++index) {
        std::uint64_t newest = 0;
        bool in_flight = false;
        for (const auto& [key, entry] : entries_) {
            if (entry.page == index) {
                if (entry.last_use > completed_) {
                    in_flight = true;
                    break;
                }
                newest = std::max(newest, entry.last_use);
            }
        }
        if (!in_flight && newest < oldest) {
            oldest = newest;
            victim = index;
        }
    }
    if (victim != pages_.size()) {
        reclaim_page(victim);
        page = victim;
        x = 0;
        y = 0;
        pages_[victim].row_height = height;
        pages_[victim].cursor_x = width;
        return true;
    }
    if (pages_.size() < kPageBudget || pages_.size() < kMaxPages) {
        Page created;
        WGPUTextureDescriptor desc{};
        desc.label = sv("glyph-atlas");
        desc.usage = WGPUTextureUsage_TextureBinding |
                     WGPUTextureUsage_CopyDst;
        desc.dimension = WGPUTextureDimension_2D;
        desc.size = {kPageSize, kPageSize, 1};
        desc.format = WGPUTextureFormat_RGBA8Unorm;
        desc.mipLevelCount = 1;
        desc.sampleCount = 1;
        created.texture = TextureHandle(
            wgpuDeviceCreateTexture(device, &desc));
        if (!created.texture) {
            return false;
        }
        created.view = TextureViewHandle(
            wgpuTextureCreateView(created.texture.get(), nullptr));
        if (!created.view) {
            return false;
        }
        pages_.push_back(std::move(created));
        page = pages_.size() - 1;
        x = 0;
        y = 0;
        pages_.back().row_height = height;
        pages_.back().cursor_x = width;
        return true;
    }
    return false;
}

void GlyphAtlas::reclaim_page(std::size_t page) {
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (it->second.page == page) {
            it = entries_.erase(it);
        } else {
            ++it;
        }
    }
    pages_[page].row_y = 0;
    pages_[page].row_height = 0;
    pages_[page].cursor_x = 0;
}

} // namespace fluido::graphics::dawn_backend
