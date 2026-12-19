// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend header: pooled scratch textures of one size and format.
// Layer isolation textures are acquired while a group is being rendered
// and returned at composite time; reuse across frames keeps the working
// set bounded by the largest concurrent demand.

#include <cstdint>
#include <vector>

#include <fluido/foundation/geometry.hpp>

#include "handles.hpp"

namespace fluido::graphics::dawn_backend {

class TexturePool {
public:
    struct Entry {
        TextureHandle texture;
        TextureViewHandle view;
        PixelSize extent{};
    };

    // Creates a texture of the requested extent and format with the given
    // usages; returns it to the pool when released. Views are created once.
    [[nodiscard]] Entry acquire(WGPUDevice device, PixelSize extent,
                                WGPUTextureFormat format, WGPUTextureUsage usage,
                                const char* label);
    void release(Entry&& entry);

private:
    std::vector<Entry> free_;
};

} // namespace fluido::graphics::dawn_backend
