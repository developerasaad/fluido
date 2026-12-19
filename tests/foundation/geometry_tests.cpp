// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Foundation geometry tests (IMPLEMENTATION.txt 7.3): rectangle
// empty/intersection/clipping, fractional-scale conversions with rounding,
// checked extent overflow, and the value-type validity boundaries.

#include "test_harness.hpp"

#include <fluido/foundation/geometry.hpp>

#include <limits>

using namespace fluido;

namespace {

void point_basics() {
    const Point a{1.0F, 2.0F};
    const Point b{-1.0F, 0.5F};
    CHECK_EQ((a + b).x, 0.0F);
    CHECK_EQ((a + b).y, 2.5F);
    CHECK_EQ((a - b).x, 2.0F);
    CHECK((-a == Point{-1.0F, -2.0F}));
    CHECK(a.is_finite());
    CHECK((!Point{std::numeric_limits<float>::quiet_NaN(), 0.0F}.is_finite()));
    CHECK_EQ(a, (Point{1.0F, 2.0F}));
}

void size_boundaries() {
    CHECK(Size{}.is_empty());
    CHECK((Size{0.0F, 5.0F}.is_empty()));
    CHECK((Size{3.0F, 4.0F}.is_valid()));
    CHECK((!Size{3.0F, 4.0F}.is_empty()));
    // Negative or non-finite extents are invalid, not empty.
    CHECK((!Size{-1.0F, 2.0F}.is_valid()));
    CHECK((!Size{-1.0F, 2.0F}.is_empty()));
    CHECK((!Size{std::numeric_limits<float>::quiet_NaN(), 2.0F}.is_valid()));
    CHECK((!Size{std::numeric_limits<float>::infinity(), 2.0F}.is_valid()));
}

void rect_containment() {
    const Rect full{Point{0.0F, 0.0F}, Size{10.0F, 10.0F}};
    CHECK(full.contains(Point{0.0F, 0.0F}));
    CHECK(full.contains(Point{10.0F, 10.0F}));
    CHECK(full.contains(Point{5.0F, 5.0F}));
    CHECK(!full.contains(Point{10.01F, 5.0F}));
    CHECK(!full.contains(Point{-0.01F, 5.0F}));
    // Empty rects contain nothing, not even a point on their origin.
    const Rect empty{};
    CHECK(empty.is_empty());
    CHECK(!empty.contains(Point{0.0F, 0.0F}));
    CHECK(full.contains(Rect{Point{1.0F, 1.0F}, Size{8.0F, 8.0F}}));
    CHECK(full.contains(full));
    CHECK(full.contains(Rect{Point{1.0F, 1.0F}, Size{9.0F, 9.0F}}));
    CHECK(!full.contains(Rect{Point{1.0F, 1.0F}, Size{9.5F, 9.5F}}));
    CHECK(!full.contains(empty));
}

void rect_intersection_and_clipping() {
    const Rect a{Point{0.0F, 0.0F}, Size{10.0F, 10.0F}};
    const Rect b{Point{5.0F, 5.0F}, Size{10.0F, 10.0F}};
    const Rect overlap = a.intersection(b);
    CHECK_EQ(overlap.origin.x, 5.0F);
    CHECK_EQ(overlap.origin.y, 5.0F);
    CHECK_EQ(overlap.size.width, 5.0F);
    CHECK_EQ(overlap.size.height, 5.0F);
    CHECK(a.intersects(b));
    CHECK_EQ(a.intersection(a), a);

    // Touching edges have no shared interior.
    const Rect touching{Point{10.0F, 0.0F}, Size{5.0F, 5.0F}};
    CHECK(!a.intersects(touching));
    CHECK(a.intersection(touching).is_empty());

    // Disjoint rects clip to the empty rect at the componentwise maximum
    // of the input origins.
    const Rect far{Point{20.0F, 20.0F}, Size{5.0F, 5.0F}};
    CHECK(!a.intersects(far));
    const Rect clipped = a.intersection(far);
    CHECK(clipped.is_empty());
    CHECK_EQ(clipped.origin.x, 20.0F);
    CHECK_EQ(clipped.origin.y, 20.0F);

    // Empty input rects clip to empty; a negative-extent rect covers no
    // area and clips to empty the same way.
    CHECK(a.intersection(Rect{}).is_empty());
    CHECK(a.intersection(Rect{Point{0.0F, 0.0F}, Size{-1.0F, 3.0F}})
              .is_empty());
}

void rect_union_and_inset() {
    const Rect a{Point{0.0F, 0.0F}, Size{10.0F, 10.0F}};
    const Rect b{Point{5.0F, 5.0F}, Size{10.0F, 10.0F}};
    const Rect bounds = a.unite(b);
    CHECK_EQ(bounds.origin.x, 0.0F);
    CHECK_EQ(bounds.origin.y, 0.0F);
    CHECK_EQ(bounds.size.width, 15.0F);
    CHECK_EQ(bounds.size.height, 15.0F);
    // Empty rects contribute nothing to a union.
    CHECK_EQ(a.unite(Rect{}), a);
    CHECK_EQ(Rect{}.unite(a), a);
    CHECK(Rect{}.unite(Rect{}).is_empty());

    const Rect panel{Point{10.0F, 10.0F}, Size{100.0F, 60.0F}};
    const Rect content = panel.inset(Insets{8.0F, 6.0F, 8.0F, 6.0F});
    CHECK_EQ(content.origin.x, 18.0F);
    CHECK_EQ(content.origin.y, 16.0F);
    CHECK_EQ(content.size.width, 84.0F);
    CHECK_EQ(content.size.height, 48.0F);
    // Insets that consume the extent collapse to the empty rect, never a
    // negative extent.
    const Rect collapsed = panel.inset(Insets{60.0F, 60.0F, 60.0F, 60.0F});
    CHECK(collapsed.is_empty());
    CHECK_EQ(collapsed.size.width, 0.0F);
    CHECK_EQ(collapsed.size.height, 0.0F);
    CHECK_EQ(panel.inset(Insets{}), panel);
}

void pixel_extent_conversions() {
    const Size logical{100.0F, 50.0F};

    // Integer and fractional scales with deterministic rounding (half away
    // from zero, per axis, computed in double precision).
    const Scale scales[]{Scale{1.0F}, Scale{1.25F}, Scale{1.5F}, Scale{2.0F}};
    const PixelSize expected[]{PixelSize{100, 50}, PixelSize{125, 63},
                               PixelSize{150, 75}, PixelSize{200, 100}};
    for (std::size_t i = 0; i < 4; ++i) {
        const auto pixels = to_pixel_size(logical, scales[i]);
        CHECK(pixels.has_value());
        CHECK_EQ(pixels->width, expected[i].width);
        CHECK_EQ(pixels->height, expected[i].height);
    }

    // Exact half rounding away from zero on both axes.
    const auto half = to_pixel_size(Size{1.5F, 2.5F}, Scale{1.0F});
    CHECK_EQ(half->width, 2u);
    CHECK_EQ(half->height, 3u);

    // The inverse conversion is exact for representable pairs.
    const auto back = to_logical_size(PixelSize{125, 63}, Scale{1.25F});
    CHECK_EQ(back.width, 100.0F);
    CHECK_NEAR(back.height, 50.4F, 1e-6);

    // Checked overflow: a valid logical size at a valid scale whose
    // product exceeds the uint32 pixel range fails with InvalidArgument.
    const auto overflow =
        to_pixel_size(Size{3.0e9F, 2.0F}, Scale{4.0F});
    CHECK(!overflow.has_value());
    CHECK_EQ(overflow.error().code(), ErrorCode::InvalidArgument);
    CHECK(!overflow.error().message().empty());

    // Invalid inputs are rejected at the conversion boundary.
    const auto bad_scale = to_pixel_size(logical, Scale{0.0F});
    CHECK(!bad_scale.has_value());
    CHECK_EQ(bad_scale.error().code(), ErrorCode::InvalidArgument);
    const auto negative =
        to_pixel_size(Size{-1.0F, 5.0F}, Scale{1.0F});
    CHECK(!negative.has_value());
    const auto nonfinite =
        to_pixel_size(Size{std::numeric_limits<float>::quiet_NaN(), 5.0F},
                      Scale{1.0F});
    CHECK(!nonfinite.has_value());

    // PixelSize arithmetic facts: exact uint64 pixel counts.
    CHECK_EQ((PixelSize{1920, 1080}.pixels()), 2'073'600ULL);
    CHECK_EQ((PixelSize{0, 100}.pixels()), 0ULL);
    CHECK((PixelSize{4294967295u, 4294967295u}.pixels() > 0ULL));
    CHECK((PixelSize{0, 100}.is_empty()));
}

} // namespace

int main() {
    point_basics();
    size_boundaries();
    rect_containment();
    rect_intersection_and_clipping();
    rect_union_and_inset();
    pixel_extent_conversions();
    return ::fluido::test::summary("foundation_geometry_tests");
}
