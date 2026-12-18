// Ports of the upstream scroll unit tests.

#include "test_harness.hpp"

#include "rendering/draw_data.hpp"

#include <fluido/context.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/panel.hpp>
#include <fluido/widgets/scroll.hpp>
#include <fluido/widgets/slider.hpp>

#include <cstddef>
#include <functional>
#include <string_view>
#include <vector>

using namespace fluido;

namespace {

void frame(
    Context& ctx, const Vec2& size, double t, const std::function<void(Ui&)>& f) {
    ctx.begin_frame(size, 1.0f, t, {});
    region(ctx, Id::make("page"), rect(0.0f, 0.0f, size.x, size.y), f);
    ctx.end_frame();
}

}  // namespace

FLUIDO_TEST(scroll, an_area_shorter_than_its_bar_does_not_panic) {
    Context ctx;
    for (int t = 0; t < 3; ++t) {
        frame(ctx, vec2(400.0f, 300.0f), t / 60.0, [](Ui& ui) {
            ScrollArea area;
            area.set_height(20.0f);
            area.show(ui, [](Ui& sub) {
                for (int i = 0; i < 20; ++i) {
                    sub.label("Row");
                }
            });
        });
    }
}

FLUIDO_TEST(scroll, a_narrow_column_is_centered_with_the_bar_at_the_edge) {
    Context ctx;
    Rect at;
    for (int t = 0; t < 3; ++t) {
        frame(ctx, vec2(1000.0f, 300.0f), t / 60.0, [&](Ui& ui) {
            ScrollArea area;
            area.set_content_width(400.0f);
            area.show(ui, [&](Ui& sub) {
                at = sub.label("Row").rect;
            });
        });
    }
    FLUIDO_EXPECT_EQ(at.min.x, 300.0f);
}

FLUIDO_TEST(scroll, masks_inside_a_fading_area_keep_its_fade) {
    Context ctx;
    ctx.begin_frame(vec2(400.0f, 300.0f), 1.0f, 0.0, {});
    region(ctx, Id::make("page"), rect(0.0f, 0.0f, 400.0f, 300.0f), [](Ui& ui) {
        ScrollArea area;
        area.set_fade(20.0f, 20.0f).set_height(100.0f);
        area.show(ui, [](Ui& sub) {
            std::size_t selected = 0;
            const std::vector<std::string_view> labels = {"One", "Two"};
            for (int i = 0; i < 10; ++i) {
                Segmented segmented(&selected, labels);
                sub.add(segmented);
            }
        });
    });
    ctx.end_frame();
    const auto& masks = ctx.paint().data.masks;
    // The first mask is the fade of the area, the rest belong to the
    // segmented controls and must be combined with it.
    FLUIDO_EXPECT(masks.size() > 1);
    if (masks.size() > 1) {
        FLUIDO_EXPECT_EQ(masks[0].parent, std::uint32_t(0));
        bool all = true;
        for (std::size_t i = 1; i < masks.size(); ++i) {
            all = all && masks[i].parent == 1;
        }
        FLUIDO_EXPECT(all);
    }
}
