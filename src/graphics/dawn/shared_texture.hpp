// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend bridge of the graphics domain for the opt-in embedding
// route (ARCHITECTURE.txt section 7.3, IMPLEMENTATION.txt section 12.4):
// the pinned Dawn interfaces of external texture import (SharedTextureMemory
// over DMA-BUF, SharedFence over sync-fd) wrapped in typed RAII with exactly
// the ownership the protocol requires. The embedding domain is the only
// consumer; the pinned C types stay inside the graphics backend.

#include <cstdint>
#include <vector>

#include "handles.hpp"

namespace fluido::graphics::dawn_backend {

// One plane of a DMA-BUF import (fd is a borrowed duplicate the caller
// owns and closes exactly once; the import does not take its ownership).
struct DmaBufPlane {
    int fd = -1;
    std::uint64_t offset = 0;
    std::uint32_t stride = 0;
};

struct DmaBufImport {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t drm_format = 0; // fourcc of the buffer
    std::uint64_t drm_modifier = 0;
    std::vector<DmaBufPlane> planes;

    bool is_valid() const noexcept {
        return width != 0 && height != 0 && !planes.empty();
    }
};

// The imported shared texture of one granted external surface. The
// lifetime is the begin/end access pair: create() imports the memory and
// the texture; the caller renders or samples under the imported acquire
// fences and calls end_access to obtain the release fences.
class ImportedTexture {
public:
    ImportedTexture() = default;
    ImportedTexture(ImportedTexture&&) noexcept;
    ImportedTexture& operator=(ImportedTexture&&) noexcept;
    ~ImportedTexture();

    bool is_valid() const noexcept { return memory_.get() != nullptr; }

    // The properties the pin reported for the import (usage, extent and
    // format); the caller validates them against its needs before access.
    WGPUTextureUsage usage() const noexcept { return properties_.usage; }
    WGPUExtent3D extent() const noexcept { return properties_.size; }
    WGPUTextureFormat format() const noexcept { return properties_.format; }

    WGPUTextureView create_view();
    WGPUTexture texture() const noexcept { return texture_.get(); }

    // Begins the access under the caller's acquire fences (borrowed; the
    // caller keeps their references and releases them itself).
    bool begin_access(std::vector<WGPUSharedFence> acquire_fences);
    // Ends the access; the returned fences are owned (the caller exports
    // or releases each). The texture is released inside; ImportedTexture is
    // empty afterwards.
    std::vector<WGPUSharedFence> end_access();

private:
    friend ImportedTexture import_dmabuf_texture(WGPUDevice device,
                                                 const DmaBufImport& import);
    SharedTextureMemoryHandle memory_;
    TextureHandle texture_;
    WGPUSharedTextureMemoryProperties properties_{};
    bool access_open_ = false;
};

// Imports one external DMA-BUF surface into the device through the pinned
// SharedTextureMemory route; an incompatible format/modifier/usage of the
// driver returns an invalid ImportedTexture (the embedding reports the
// Unsupported error).
[[nodiscard]] ImportedTexture import_dmabuf_texture(WGPUDevice device,
                                                   const DmaBufImport& import);

// Imports a signalled sync-fd as a shared fence (the fd stays the caller's;
// it is not closed by the import).
[[nodiscard]] SharedFenceHandle import_syncfd_fence(WGPUDevice device,
                                                    int fd);

// Exports one owned shared fence as a sync-fd (the returned fd is owned by
// the caller); -1 when the backend cannot export this fence type.
[[nodiscard]] int export_syncfd_fence(WGPUSharedFence fence);

// The texture view of a granted same-device texture (the host keeps the
// texture's ownership; the view is owned by the caller through the
// returned handle).
[[nodiscard]] TextureViewHandle wrap_texture_view(WGPUTexture texture);

} // namespace fluido::graphics::dawn_backend
