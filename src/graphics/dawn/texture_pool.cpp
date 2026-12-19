// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "texture_pool.hpp"

#include <utility>

namespace fluido::graphics::dawn_backend {

TexturePool::Entry TexturePool::acquire(WGPUDevice device, PixelSize extent,
                                        WGPUTextureFormat format,
                                        WGPUTextureUsage usage,
                                        const char* label) {
    for (auto it = free_.begin(); it != free_.end(); ++it) {
        if (it->extent == extent) {
            Entry entry = std::move(*it);
            free_.erase(it);
            return entry;
        }
    }
    Entry entry;
    WGPUTextureDescriptor desc{};
    desc.label = sv(label);
    desc.usage = usage;
    desc.dimension = WGPUTextureDimension_2D;
    desc.size = {extent.width, extent.height, 1};
    desc.format = format;
    desc.mipLevelCount = 1;
    desc.sampleCount = 1;
    entry.texture = TextureHandle(wgpuDeviceCreateTexture(device, &desc));
    if (!entry.texture) {
        return entry;
    }
    entry.view =
        TextureViewHandle(wgpuTextureCreateView(entry.texture.get(), nullptr));
    entry.extent = extent;
    return entry;
}

void TexturePool::release(Entry&& entry) {
    if (entry.texture) {
        free_.push_back(std::move(entry));
    }
}

} // namespace fluido::graphics::dawn_backend
