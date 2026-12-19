// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private graphics domain header: path flattening and stroke outline
// construction. The renderer flattens curves with a scale-aware tolerance
// and rasterizes fills/stroke outlines through raster.hpp; the analytical
// primitive shapes never enter this route.

#include <vector>

#include <fluido/foundation/geometry.hpp>
#include <fluido/graphics/path.hpp>

// Export control for the designated test seam (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// One flattened closed subpath in local coordinates (the closing edge back
// to the first point is implicit).
using Polygon = std::vector<Point>;

// Flattens a path's curves into polygons with the given chordal tolerance
// in local units. Tolerance is derived from the target scale by the
// caller, which keeps flattening bounded by the raster resolution.
[[nodiscard]] FLUIDO_API std::vector<Polygon> flatten_path(
    const Path& path, float tolerance);

// Outline polygons of a stroked path: the winding-union region swept by a
// disc of the stroke width moving along the flattened subpaths, with the
// recorded caps, joins and miter limit. Filling the outlines with the
// winding rule yields the stroke area including self-intersecting and
// sharp-angle cases.
[[nodiscard]] FLUIDO_API std::vector<Polygon> stroke_outline(
    const Path& path, const StrokeStyle& style, float tolerance);

} // namespace fluido
