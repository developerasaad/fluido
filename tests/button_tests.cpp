// Port of the upstream button.rs unit test (drops_part_completely).

#include "test_harness.hpp"

#include "rendering/draw_data.hpp"

#include <fluido/context.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/button.hpp>

#include <vector>

using namespace fluido;

FLUIDO_TEST(button, drops_part_completely) {
    Context ctx;
    const std::vector<std::pair<Icon, Color>> items{
        {Icon::Star, Color::RED()}, {Icon::Heart, Color::BLUE()}};
    const auto frame = [&](std::size_t i, const std::vector<Event>& ev) {
        ctx.begin_frame(vec2(600.0f, 200.0f), 1.0f, static_cast<double>(i) / 60.0, ev);
        const std::size_t l = ctx.layer(Id::make("l"), Order::Content);
        Ui ui(ctx, l, Id::make("u"), rect(20.0f, 20.0f, 500.0f, 100.0f));
        SplitButton(Icon::Plus, items).show(ui);
        ctx.end_frame();
        return ctx.paint().data.glasses[0].fuse;
    };
    FLUIDO_EXPECT_EQ(frame(0, {}), 0.0f);
    frame(1, {Event::pointer_moved(vec2(45.0f, 45.0f))});
    frame(2, {Event::pointer_down()});
    frame(3, {Event::pointer_up()});
    float max_fuse = 0.0f;
    float last_fuse = 0.0f;
    for (std::size_t i = 4; i < 120; ++i) {
        last_fuse = frame(i, {});
        max_fuse = std::max(max_fuse, last_fuse);
    }
    // They pull while parting.
    FLUIDO_EXPECT(max_fuse > 10.0f);
    FLUIDO_EXPECT_EQ(last_fuse, 0.0f);
}
