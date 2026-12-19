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
#include "pipelines.hpp"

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

struct LuminanceOutcome {
    bool ok = false;
    std::string failure;
    double mean = 0.0;
    double deviation = 0.0;
};

// Runs the luminance statistics compute shader over one region of a
// measured target view and maps the two result floats. This is the
// explicit debug/headless measurement path: blocking by contract, like
// read_target_pixels.
[[nodiscard]] LuminanceOutcome measure_target_luminance(
    WGPUInstance instance, WGPUDevice device, WGPUQueue queue,
    const Pipelines& pipelines, WGPUTextureView measured,
    const Rect& roi, const PixelSize& extent);

} // namespace fluido::graphics::dawn_backend
