// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "raster.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace fluido {

namespace {

// Sub-sample grid inside each pixel: four rows and columns at the centers
// of equal quarters.
constexpr int kSubRows = 4;
constexpr int kSubCols = 4;

struct Crossing {
    float x = 0.0F;
    int direction = 0; // +1 when the edge runs downward (y increasing)
};

} // namespace

RasterMask rasterize_region(std::uint32_t width, std::uint32_t height,
                            const std::vector<std::vector<Point>>& subpaths,
                            FillRule rule) {
    RasterMask mask;
    mask.width = width;
    mask.height = height;
    if (width == 0 || height == 0) {
        return mask;
    }
    mask.coverage.assign(std::size_t(width) * height, 0);

    // Collect the edges once as flat segments, including each subpath's
    // implicit closing edge; zero-length closing edges of explicitly closed
    // polygons never cross a sample row and are skipped naturally.
    struct Edge {
        float x0 = 0.0F;
        float y0 = 0.0F;
        float x1 = 0.0F;
        float y1 = 0.0F;
    };
    std::vector<Edge> edges;
    for (const std::vector<Point>& subpath : subpaths) {
        for (std::size_t i = 0; i < subpath.size(); ++i) {
            const Point& a = subpath[i];
            const Point& b = subpath[(i + 1) % subpath.size()];
            edges.push_back(Edge{a.x, a.y, b.x, b.y});
        }
    }

    std::vector<Crossing> row_crossings;
    std::vector<int> counts;
    for (std::uint32_t py = 0; py < height; ++py) {
        counts.assign(width, 0);
        for (int sr = 0; sr < kSubRows; ++sr) {
            // Sample row y inside pixel py.
            const float y = float(py) + (float(sr) + 0.5F) / kSubRows;

            row_crossings.clear();
            for (const Edge& edge : edges) {
                // The edge crosses the horizontal line y strictly between
                // its endpoints; horizontal edges never cross.
                const bool above0 = edge.y0 > y;
                const bool above1 = edge.y1 > y;
                if (above0 == above1) {
                    continue;
                }
                const float t = (y - edge.y0) / (edge.y1 - edge.y0);
                row_crossings.push_back(
                    Crossing{edge.x0 + t * (edge.x1 - edge.x0),
                             edge.y1 > edge.y0 ? 1 : -1});
            }
            std::sort(row_crossings.begin(), row_crossings.end(),
                      [](const Crossing& a, const Crossing& b) {
                          return a.x < b.x;
                      });

            // Sweep the sample columns of every pixel of the row; the
            // winding at a sample is the accumulated directions of the
            // crossings at or left of it.
            std::size_t next = 0;
            int winding = 0;
            for (std::uint32_t px = 0; px < width; ++px) {
                for (int sc = 0; sc < kSubCols; ++sc) {
                    const float x = float(px) + (float(sc) + 0.5F) / kSubCols;
                    while (next < row_crossings.size() &&
                           row_crossings[next].x <= x) {
                        winding += row_crossings[next].direction;
                        ++next;
                    }
                    const bool inside = rule == FillRule::Winding
                                            ? winding != 0
                                            : (winding % 2) != 0;
                    if (inside) {
                        ++counts[px];
                    }
                }
            }
        }
        for (std::uint32_t px = 0; px < width; ++px) {
            if (counts[px] > 0) {
                mask.coverage[std::size_t(py) * width + px] =
                    std::uint8_t((counts[px] * 255 + 8) / (kSubRows * kSubCols));
            }
        }
    }
    return mask;
}

} // namespace fluido
