// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private graphics domain header: the scale-aware coverage rasterizer used
// for generic path fills and stroked outlines (IMPLEMENTATION.txt 8.1: one
// bounded rasterization approach for the general path route, analytic
// coverage remaining reserved for the common primitives).
//
// Coverage is computed by 4x4 supersampling of the point-in-polygon test:
// deterministic for both fill rules, 16 coverage levels per pixel, exact
// on half-plane geometry and quantized within one sample step elsewhere.

#include <cstdint>
#include <vector>

#include <fluido/foundation/geometry.hpp>
#include <fluido/graphics/path.hpp>

// Export control for the designated test seam (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

struct RasterMask {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> coverage; // one byte per pixel, 0..255

    bool is_empty() const noexcept { return width == 0 || height == 0; }
};

// Rasterizes closed subpaths given in mask-local pixel coordinates into an
// R8 coverage mask of exactly the requested extent. Coordinates may extend
// beyond the extent; the winding sweep still accounts for their crossings
// so partial coverage at the mask edges is correct. Degenerate subpaths
// (fewer than three points) contribute nothing.
[[nodiscard]] FLUIDO_API RasterMask rasterize_region(
    std::uint32_t width, std::uint32_t height,
    const std::vector<std::vector<Point>>& subpaths, FillRule rule);

} // namespace fluido
