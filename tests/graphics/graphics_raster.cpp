// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Rasterizer tests: coverage of both fill rules against analytically
// computable expectations, holes and clipping behavior at mask borders.

#include "raster.hpp"
#include "path_geometry.hpp"

#include <cmath>

#include "test_harness.hpp"

using namespace fluido;

namespace {

// Area fraction of the unit square [0,1]^2 under the half plane
// x + y <= t, for the analytic diagonal checks.
float half_plane_area(float t) {
    if (t <= 0.0F) {
        return 0.0F;
    }
    if (t >= 2.0F) {
        return 1.0F;
    }
    return t <= 1.0F ? t * t * 0.5F : 1.0F - (2.0F - t) * (2.0F - t) * 0.5F;
}

} // namespace

int main() {
    // Full square covers every pixel completely.
    {
        const std::vector<Polygon> square{
            Polygon{Point{0.0F, 0.0F}, Point{8.0F, 0.0F},
                    Point{8.0F, 8.0F}, Point{0.0F, 8.0F}}};
        const RasterMask mask =
            rasterize_region(8, 8, square, FillRule::Winding);
        CHECK(mask.coverage.size() == 64);
        bool all_full = true;
        for (std::uint8_t value : mask.coverage) {
            if (value != 255) {
                all_full = false;
            }
        }
        CHECK(all_full);
    }

    // Half-plane through the pixel centers: each pixel of the diagonal
    // band is half covered; pixels away from it are fully covered or empty.
    {
        // The triangle (0,0)-(16,0)-(0,16) covers each pixel row below the
        // diagonal x + y < 16.
        const std::vector<Polygon> triangle{
            Polygon{Point{0.0F, 0.0F}, Point{16.0F, 0.0F},
                    Point{0.0F, 16.0F}}};
        const RasterMask mask =
            rasterize_region(16, 16, triangle, FillRule::Winding);
        CHECK(mask.coverage[std::size_t(0) * 16 + 0] == 255);
        // Pixel (15, 0) touches the diagonal through its corner region:
        // partially covered (samples below the line), never full or empty.
        const std::uint8_t corner = mask.coverage[std::size_t(0) * 16 + 15];
        CHECK(corner > 0 && corner < 255);
        CHECK(corner <= 128); // at most half of the symmetric sample grid
        // Pixel (15, 15) is far outside the triangle.
        CHECK(mask.coverage[std::size_t(15) * 16 + 15] == 0);
        // Pixel (0,0) fully inside.
        CHECK(mask.coverage[std::size_t(0) * 16 + 0] == 255);
    }

    // Analytic coverage of the diagonal half plane: pixel (x, y) of the
    // rasterized triangle has coverage within one sample step of the exact
    // area of the half plane in that pixel.
    {
        const std::vector<Polygon> triangle{
            Polygon{Point{0.0F, 0.0F}, Point{32.0F, 0.0F},
                    Point{0.0F, 32.0F}}};
        const RasterMask mask =
            rasterize_region(32, 32, triangle, FillRule::Winding);
        int mismatches = 0;
        for (std::uint32_t y = 0; y < 32; ++y) {
            for (std::uint32_t x = 0; x < 32; ++x) {
                // Exact covered area of pixel [x,x+1)x[y,y+1) by
                // x + y' <= 32 (the triangle covers points with
                // px + py <= 32).
                const float t = 32.0F - (float(x) + float(y));
                const float exact = half_plane_area(t);
                const float got =
                    float(mask.coverage[std::size_t(y) * 32 + x]) / 255.0F;
                if (std::fabs(got - exact) > 2.0F / 16.0F + 0.01F) {
                    ++mismatches;
                }
            }
        }
        CHECK(mismatches == 0);
    }

    // Winding rule with an opposite-direction hole fills the ring only.
    {
        const std::vector<Polygon> ring{
            Polygon{Point{0.0F, 0.0F}, Point{8.0F, 0.0F},
                    Point{8.0F, 8.0F}, Point{0.0F, 8.0F}},
            Polygon{Point{3.0F, 3.0F}, Point{3.0F, 5.0F},
                    Point{5.0F, 5.0F}, Point{5.0F, 3.0F}}};
        const RasterMask mask = rasterize_region(8, 8, ring, FillRule::Winding);
        CHECK(mask.coverage[std::size_t(0) * 8 + 0] == 255);
        CHECK(mask.coverage[std::size_t(4) * 8 + 4] == 0);
        CHECK(mask.coverage[std::size_t(1) * 8 + 6] == 255);
    }

    // Even-odd rule: a same-direction nested square still produces a hole.
    {
        const std::vector<Polygon> nested{
            Polygon{Point{0.0F, 0.0F}, Point{8.0F, 0.0F},
                    Point{8.0F, 8.0F}, Point{0.0F, 8.0F}},
            Polygon{Point{3.0F, 3.0F}, Point{5.0F, 3.0F},
                    Point{5.0F, 5.0F}, Point{3.0F, 5.0F}}};
        const RasterMask mask =
            rasterize_region(8, 8, nested, FillRule::EvenOdd);
        CHECK(mask.coverage[std::size_t(0) * 8 + 0] == 255);
        CHECK(mask.coverage[std::size_t(4) * 8 + 4] == 0);
    }

    // Winding rule with same-direction nesting covers the inner area (no
    // hole): the opposite of the even-odd case.
    {
        const std::vector<Polygon> nested{
            Polygon{Point{0.0F, 0.0F}, Point{8.0F, 0.0F},
                    Point{8.0F, 8.0F}, Point{0.0F, 8.0F}},
            Polygon{Point{3.0F, 3.0F}, Point{5.0F, 3.0F},
                    Point{5.0F, 5.0F}, Point{3.0F, 5.0F}}};
        const RasterMask mask =
            rasterize_region(8, 8, nested, FillRule::Winding);
        CHECK(mask.coverage[std::size_t(4) * 8 + 4] == 255);
    }

    // Polygons extending beyond the mask still accumulate winding inside it.
    {
        const std::vector<Polygon> big{
            Polygon{Point{-100.0F, -100.0F}, Point{100.0F, -100.0F},
                    Point{100.0F, 100.0F}, Point{-100.0F, 100.0F}}};
        const RasterMask mask =
            rasterize_region(8, 8, big, FillRule::Winding);
        bool all_full = true;
        for (std::uint8_t value : mask.coverage) {
            if (value != 255) {
                all_full = false;
            }
        }
        CHECK(all_full);
    }

    // Degenerate subpaths cover nothing.
    {
        const std::vector<Polygon> line{
            Polygon{Point{0.0F, 0.0F}, Point{4.0F, 4.0F}}};
        const RasterMask mask = rasterize_region(8, 8, line, FillRule::Winding);
        bool all_empty = true;
        for (std::uint8_t value : mask.coverage) {
            if (value != 0) {
                all_empty = false;
            }
        }
        CHECK(all_empty);
    }

    return ::fluido::test::summary("graphics_raster_tests");
}
