// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Path geometry tests: recording, bounds, flattening and stroke outline
// construction against analytically known geometry.

#include "path_geometry.hpp"

#include <cmath>

#include "test_harness.hpp"

#include <fluido/graphics/path.hpp>

using namespace fluido;

namespace {

// A tolerance at the flatten quality used by the renderer: the chordal
// error bound of the flattening.
constexpr float kFlattenTolerance = 0.25F;

Path circle_path(Point center, float radius, int segments) {
    Path path;
    path.move_to(Point{center.x + radius, center.y});
    for (int i = 1; i < segments; ++i) {
        const float angle = 2.0F * 3.14159265358979F * float(i) / segments;
        path.line_to(Point{center.x + radius * std::cos(angle),
                           center.y + radius * std::sin(angle)});
    }
    path.close();
    return path;
}

} // namespace

int main() {
    // Recording and bounds.
    {
        Path path;
        path.move_to(Point{0.0F, 0.0F});
        path.line_to(Point{10.0F, 0.0F});
        path.quadratic_to(Point{10.0F, 5.0F}, Point{10.0F, 10.0F});
        path.close();
        CHECK(path.is_valid());
        const Rect bounds = path.bounds();
        CHECK_NEAR(bounds.left(), 0.0F, 1e-6F);
        CHECK_NEAR(bounds.top(), 0.0F, 1e-6F);
        CHECK_NEAR(bounds.right(), 10.0F, 1e-6F);
        CHECK_NEAR(bounds.bottom(), 10.0F, 1e-6F);
        CHECK(path.segments().size() == 4);
        CHECK(path.fill_rule() == FillRule::Winding);
        path.set_fill_rule(FillRule::EvenOdd);
        CHECK(path.fill_rule() == FillRule::EvenOdd);
    }

    // Empty path.
    {
        Path path;
        CHECK(path.is_empty());
        CHECK(path.bounds().is_empty());
        CHECK(flatten_path(path, kFlattenTolerance).empty());
        CHECK(stroke_outline(path, StrokeStyle{}, kFlattenTolerance).empty());
    }

    // Flattening of a quadratic: the segment endpoints are on the curve and
    // the chordal error is bounded by the tolerance.
    {
        Path path;
        path.move_to(Point{0.0F, 0.0F});
        path.quadratic_to(Point{30.0F, 0.0F}, Point{30.0F, 30.0F});
        const std::vector<Polygon> polygons =
            flatten_path(path, kFlattenTolerance);
        CHECK(polygons.size() == 1);
        const Polygon& polygon = polygons.front();
        CHECK((polygon.front() == Point{0.0F, 0.0F}));
        CHECK((polygon.back() == Point{30.0F, 30.0F}));
        // The analytical midpoint of the quadratic at t = 0.5 is (22.5, 7.5).
        bool near_midpoint = false;
        for (const Point& point : polygon) {
            if (std::fabs(point.x - 22.5F) < kFlattenTolerance &&
                std::fabs(point.y - 7.5F) < kFlattenTolerance) {
                near_midpoint = true;
            }
        }
        CHECK(near_midpoint);
    }

    // Cubic flattening keeps endpoints.
    {
        Path path;
        path.move_to(Point{0.0F, 0.0F});
        path.cubic_to(Point{10.0F, 20.0F}, Point{20.0F, -10.0F},
                       Point{30.0F, 0.0F});
        const std::vector<Polygon> polygons =
            flatten_path(path, kFlattenTolerance);
        CHECK(polygons.size() == 1);
        CHECK((polygons.front().front() == Point{0.0F, 0.0F}));
        CHECK((polygons.front().back() == Point{30.0F, 0.0F}));
    }

    // Subpaths: two triangles stay two polygons.
    {
        Path path;
        path.move_to(Point{0.0F, 0.0F});
        path.line_to(Point{4.0F, 0.0F});
        path.line_to(Point{0.0F, 4.0F});
        path.close();
        path.move_to(Point{10.0F, 10.0F});
        path.line_to(Point{14.0F, 10.0F});
        path.line_to(Point{10.0F, 14.0F});
        path.close();
        const std::vector<Polygon> polygons =
            flatten_path(path, kFlattenTolerance);
        CHECK(polygons.size() == 2);
    }

    // Butt-capped horizontal stroke: the outline is the padded rectangle
    // [0, 10] x [-1, 1] as a closed polygon.
    {
        Path path;
        path.move_to(Point{0.0F, 0.0F});
        path.line_to(Point{10.0F, 0.0F});
        StrokeStyle style;
        style.width = 2.0F;
        style.cap = StrokeCap::Butt;
        const std::vector<Polygon> outlines =
            stroke_outline(path, style, kFlattenTolerance);
        CHECK(outlines.size() == 1);
        float min_x = 1e9F;
        float max_x = -1e9F;
        float min_y = 1e9F;
        float max_y = -1e9F;
        for (const Point& point : outlines.front()) {
            min_x = std::min(min_x, point.x);
            max_x = std::max(max_x, point.x);
            min_y = std::min(min_y, point.y);
            max_y = std::max(max_y, point.y);
        }
        CHECK_NEAR(min_x, 0.0F, 1e-5F);
        CHECK_NEAR(max_x, 10.0F, 1e-5F);
        CHECK_NEAR(min_y, -1.0F, 1e-5F);
        CHECK_NEAR(max_y, 1.0F, 1e-5F);
    }

    // Round-capped stroke of a zero-length segment at (5, 5) with width 2 is
    // a disc of radius 1: the outline bounds are the padded square.
    {
        Path path;
        path.move_to(Point{5.0F, 5.0F});
        path.line_to(Point{5.0F, 5.0F});
        StrokeStyle style;
        style.width = 2.0F;
        style.cap = StrokeCap::Round;
        const std::vector<Polygon> outlines =
            stroke_outline(path, style, kFlattenTolerance);
        CHECK(outlines.size() == 1);
        float min_x = 1e9F;
        float max_x = -1e9F;
        float min_y = 1e9F;
        float max_y = -1e9F;
        for (const Point& point : outlines.front()) {
            min_x = std::min(min_x, point.x);
            max_x = std::max(max_x, point.x);
            min_y = std::min(min_y, point.y);
            max_y = std::max(max_y, point.y);
        }
        // The discretized arc approximates the disc within its chord error.
        CHECK_NEAR(min_x, 4.0F, 0.3F);
        CHECK_NEAR(max_x, 6.0F, 0.3F);
        CHECK_NEAR(min_y, 4.0F, 0.3F);
        CHECK_NEAR(max_y, 6.0F, 0.3F);
    }

    // Miter corner of a right angle: the outer corner of the turn at
    // (10, 0) of the path (0,0)-(10,0)-(10,10) reaches (11, -1) for
    // width 2 (miter length sqrt(2), ratio sqrt(2)/2 within the limit).
    {
        Path path;
        path.move_to(Point{0.0F, 0.0F});
        path.line_to(Point{10.0F, 0.0F});
        path.line_to(Point{10.0F, 10.0F});
        StrokeStyle style;
        style.width = 2.0F;
        style.cap = StrokeCap::Butt;
        style.join = StrokeJoin::Miter;
        const std::vector<Polygon> outlines =
            stroke_outline(path, style, kFlattenTolerance);
        CHECK(outlines.size() == 1);
        bool has_miter_corner = false;
        for (const Point& point : outlines.front()) {
            if (std::fabs(point.x - 11.0F) < 1e-5F &&
                std::fabs(point.y + 1.0F) < 1e-5F) {
                has_miter_corner = true;
            }
        }
        CHECK(has_miter_corner);
    }

    // A sharp zigzag whose miter ratio exceeds the limit is beveled: the
    // miter apex (far past the segments) must not appear in the outline.
    {
        Path path;
        path.move_to(Point{0.0F, 0.0F});
        path.line_to(Point{10.0F, 0.0F});
        path.line_to(Point{1.0F, 3.0F});
        StrokeStyle style;
        style.width = 2.0F;
        style.cap = StrokeCap::Butt;
        style.join = StrokeJoin::Miter;
        style.miter_limit = 1.0F;
        const std::vector<Polygon> outlines =
            stroke_outline(path, style, kFlattenTolerance);
        CHECK(outlines.size() == 1);
        // The miter apex of the sharp turn would lie near (16.3, -2.3);
        // a bevel keeps every outline point within the padded segment hull.
        float max_x = -1e9F;
        for (const Point& point : outlines.front()) {
            max_x = std::max(max_x, point.x);
        }
        CHECK(max_x < 12.0F);
    }

    // The outline of a closed circle is one closed polygon whose bounds are
    // the padded square of the circle.
    {
        const Path path = circle_path(Point{20.0F, 20.0F}, 10.0F, 32);
        StrokeStyle style;
        style.width = 2.0F;
        const std::vector<Polygon> outlines =
            stroke_outline(path, style, kFlattenTolerance);
        CHECK(outlines.size() >= 1);
        float min_x = 1e9F;
        float max_x = -1e9F;
        float min_y = 1e9F;
        float max_y = -1e9F;
        for (const Polygon& polygon : outlines) {
            for (const Point& point : polygon) {
                min_x = std::min(min_x, point.x);
                max_x = std::max(max_x, point.x);
                min_y = std::min(min_y, point.y);
                max_y = std::max(max_y, point.y);
            }
        }
        CHECK_NEAR(min_x, 9.0F, 0.5F);
        CHECK_NEAR(max_x, 31.0F, 0.5F);
        CHECK_NEAR(min_y, 9.0F, 0.5F);
        CHECK_NEAR(max_y, 31.0F, 0.5F);
    }

    // StrokeStyle validation.
    {
        StrokeStyle style;
        CHECK(style.is_valid());
        style.width = 0.0F;
        CHECK(!style.is_valid());
        style.width = 1.0F;
        style.miter_limit = 0.5F;
        CHECK(!style.is_valid());
        style.miter_limit = 4.0F;
        CHECK(style.is_valid());
    }

    return ::fluido::test::summary("graphics_path_tests");
}
