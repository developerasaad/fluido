// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend header: the explicit blocking readback of a target's
// stored bytes. Only the renderer's debug/headless read_pixels path uses
// it; normal rendering never blocks on the GPU.

#include <vector>

#include <fluido/graphics/renderer.hpp>

#include "handles.hpp"

namespace fluido::graphics::dawn_backend {

struct ReadbackOutcome {
    bool ok = false;
    std::string failure;
    std::vector<std::byte> bytes;
};

// Copies the target texture into a map-read buffer, submits, waits for the
// map and returns the raw texel bytes.
[[nodiscard]] ReadbackOutcome read_target_pixels(
    WGPUInstance instance, WGPUDevice device, WGPUQueue queue,
    WGPUTexture texture, const TargetMetadata& metadata);

} // namespace fluido::graphics::dawn_backend
