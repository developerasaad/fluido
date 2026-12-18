// Ports of the input unit tests of rust-glass (input.rs).

#include "test_harness.hpp"

#include <fluido/input.hpp>

using namespace fluido;

FLUIDO_TEST(input, click_within_one_frame_is_not_lost) {
    Input i = Input::make();
    i.begin(
        {Event::pointer_moved(vec2(1.0f, 1.0f)), Event::pointer_down(), Event::pointer_up()},
        0.0);
    FLUIDO_EXPECT(i.pressed && i.down && !i.released && i.pending());
    i.begin({}, 0.016);
    FLUIDO_EXPECT(!i.pressed && !i.down && i.released);
}

FLUIDO_TEST(input, double_click) {
    Input i = Input::make();
    const struct {
        double t;
        bool want;
    } steps[] = {{0.0, false}, {0.2, true}, {0.3, false}};
    for (const auto& [t, want] : steps) {
        i.begin({Event::pointer_moved(vec2(1.0f, 1.0f)), Event::pointer_down()}, t);
        FLUIDO_EXPECT_EQ(i.double_clicked, want);
        i.begin({Event::pointer_up()}, t + 0.05);
    }
}
