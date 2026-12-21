// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend header: the RenderTarget implementation. One target is
// one output texture lease with its metadata; creation validates the extent
// and the alpha/format combination, and the lease stays alive until the GPU
// work that last wrote it has completed.
//
// A target either owns its texture (the offscreen acquisition of
// Renderer::create_target) or borrows one (the native presentation target:
// the swapchain texture of a Wayland surface session, whose lifetime is the
// acquire/present pair of the session; borrowed views are created here and
// released with the lease, the texture itself is never released).

#include <fluido/foundation/error.hpp>
#include <fluido/graphics/renderer.hpp>

#include "handles.hpp"

namespace fluido::graphics::dawn_backend {

struct TargetImpl {
    TextureHandle texture;     // owning targets only
    TextureViewHandle view;    // always owned (created from either kind)
    TargetMetadata metadata{};
    std::uint64_t last_used_submission = 0;
    // A borrowed target never releases the texture (the presentation
    // session owns it) and cannot be read back.
    bool borrowed = false;
    WGPUTexture borrowed_texture = nullptr;
};

// Creates the output texture of a target descriptor; the format of the
// metadata maps to the native texture format.
[[nodiscard]] Result<TargetImpl> create_target_impl(WGPUDevice device,
                                                    const TargetDescriptor& descriptor,
                                                    std::uint32_t generation);

// Wraps one externally owned output texture (the acquired swapchain
// texture of a native surface) into a borrowed target lease. The texture
// stays owned by the caller; only the view belongs to the lease.
[[nodiscard]] Result<TargetImpl> wrap_target_impl(WGPUTexture texture,
                                                  const TargetDescriptor& descriptor,
                                                  std::uint32_t generation);

// Native texture format of a target format.
[[nodiscard]] Result<WGPUTextureFormat> target_texture_format(
    TargetFormat format);

} // namespace fluido::graphics::dawn_backend
