// Ports of the geometry unit tests of rust-glass (geometry.rs).

#include "test_harness.hpp"

#include <fluido/geometry.hpp>

using namespace fluido;

FLUIDO_TEST(geometry, union_with_nothing_is_identity) {
    const Rect r = rect(1.0f, 2.0f, 3.0f, 4.0f);
    FLUIDO_EXPECT_EQ(Rect::NOTHING().union_with(r), r);
}

FLUIDO_TEST(geometry, clamp_inside_moves_without_resizing) {
    const Rect r =
        rect(90.0f, -5.0f, 20.0f, 10.0f).clamp_inside(rect(0.0f, 0.0f, 100.0f, 100.0f));
    FLUIDO_EXPECT_EQ(r, rect(80.0f, 0.0f, 20.0f, 10.0f));
}
