// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend header: the RenderTarget implementation. One target is
// one output texture lease with its metadata; creation validates the extent
// and the alpha/format combination, and the lease stays alive until the GPU
// work that last wrote it has completed.

#include <fluido/foundation/error.hpp>
#include <fluido/graphics/renderer.hpp>

#include "handles.hpp"

namespace fluido::graphics::dawn_backend {

struct TargetImpl {
    TextureHandle texture;
    TextureViewHandle view;
    TargetMetadata metadata{};
    std::uint64_t last_used_submission = 0;
};

// Creates the output texture of a target descriptor; the format of the
// metadata maps to the native texture format.
[[nodiscard]] Result<TargetImpl> create_target_impl(WGPUDevice device,
                                                    const TargetDescriptor& descriptor,
                                                    std::uint32_t generation);

// Native texture format of a target format.
[[nodiscard]] WGPUTextureFormat target_texture_format(
    TargetFormat format, Result<std::string>& failure);

} // namespace fluido::graphics::dawn_backend
