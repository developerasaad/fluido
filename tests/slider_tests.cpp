// Ports of the upstream interaction tests for the slider, toggle and
// segmented controls (tests/interaction.rs excerpts).

#include "test_harness.hpp"

#include <fluido/ui.hpp>
#include <fluido/widgets/panel.hpp>
#include <fluido/widgets/controls.hpp>
#include <fluido/widgets/slider.hpp>

#include <functional>

using namespace fluido;

namespace {

struct Rig {
    Context ctx;
    double t = 0.0;

    void frame(const std::vector<Event>& ev, const std::function<void(Context&)>& f) {
        t += 1.0 / 60.0;
        ctx.begin_frame(vec2(800.0f, 600.0f), 1.0f, t, ev);
        f(ctx);
        ctx.end_frame();
        for (int i = 0; i < 3; ++i) {
            if (!ctx.wants_relayout()) break;
            ctx.begin_frame(vec2(800.0f, 600.0f), 1.0f, t, {});
            f(ctx);
            ctx.end_frame();
        }
    }
    void idle(int n, const std::function<void(Context&)>& f) {
        for (int i = 0; i < n; ++i) frame({}, f);
    }
    void click(const Vec2& p, const std::function<void(Context&)>& f) {
        frame({Event::pointer_moved(p)}, f);
        frame({Event::pointer_down()}, f);
        frame({Event::pointer_up()}, f);
        frame({}, f);
    }
    void drag(const Vec2& a, const Vec2& b, const std::function<void(Context&)>& f) {
        frame({Event::pointer_moved(a)}, f);
        frame({Event::pointer_down()}, f);
        for (int i = 1; i <= 20; ++i) {
            frame({Event::pointer_moved(a.lerp(b, static_cast<float>(i) / 20.0f))}, f);
        }
        idle(30, f);
        frame({Event::pointer_up()}, f);
        frame({}, f);
    }
};

void page(Context& ctx, const std::function<void(Ui&)>& f) {
    region(ctx, Id::make("page"), rect(50.0f, 50.0f, 600.0f, 500.0f), f);
}

}  // namespace

FLUIDO_TEST(interaction, slider_drags_to_both_ends_and_clamps) {
    Rig rig;
    float v = 0.5f;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& u) {
            Slider slider(&v, 0.0f, 1.0f);
            slider.set_width(300.0f);
            u.add(slider);
        });
    };
    rig.idle(2, ui);
    rig.drag(vec2(200.0f, 66.0f), vec2(780.0f, 66.0f), ui);
    rig.idle(40, ui);
    FLUIDO_EXPECT_NEAR(v, 1.0f, 1e-4);
    rig.drag(vec2(331.0f, 66.0f), vec2(0.0f, 66.0f), ui);
    FLUIDO_EXPECT_NEAR(v, 0.0f, 1e-4);
}

FLUIDO_TEST(interaction, stepped_slider_snaps) {
    Rig rig;
    float v = 0.0f;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& u) {
            Slider slider(&v, 0.0f, 10.0f);
            slider.set_step(2.5f).set_width(300.0f);
            u.add(slider);
        });
    };
    rig.idle(2, ui);
    rig.drag(vec2(68.0f, 66.0f), vec2(210.0f, 66.0f), ui);
    FLUIDO_EXPECT_NEAR(v, 5.0f, 1e-4);
}

FLUIDO_TEST(interaction, toggle_by_tap_and_by_drag) {
    Rig rig;
    bool on = false;
    {
        const auto ui = [&](Context& ctx) {
            page(ctx, [&](Ui& u) {
                u.horizontal([&](Ui& row) {
                    Toggle toggle(on);
                    row.add(toggle);
                });
            });
        };
        rig.idle(3, ui);
        rig.click(vec2(65.0f, 65.0f), ui);
        rig.idle(60, ui);
    }
    FLUIDO_EXPECT(on);
    {
        const auto ui = [&](Context& ctx) {
            page(ctx, [&](Ui& u) {
                u.horizontal([&](Ui& row) {
                    Toggle toggle(on);
                    row.add(toggle);
                });
            });
        };
        rig.drag(vec2(92.0f, 65.0f), vec2(40.0f, 65.0f), ui);
    }
    FLUIDO_EXPECT(!on);
}

FLUIDO_TEST(interaction, segmented_tap_drag_and_keys) {
    Rig rig;
    std::size_t sel = 0;
    const std::vector<std::string_view> labels = {"A", "B", "C"};
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& u) {
            Segmented segmented(&sel, labels);
            segmented.set_width(300.0f);
            u.add(segmented);
        });
    };
    rig.idle(3, ui);
    rig.idle(60, ui);
    FLUIDO_EXPECT_EQ(sel, std::size_t(0));
    rig.click(vec2(300.0f, 66.0f), ui);
    rig.idle(60, ui);
    FLUIDO_EXPECT_EQ(sel, std::size_t(2));
    rig.drag(vec2(300.0f, 66.0f), vec2(200.0f, 66.0f), ui);
    rig.idle(60, ui);
    FLUIDO_EXPECT_EQ(sel, std::size_t(1));
    rig.frame({Event::key(Key::Tab())}, ui);
    rig.frame({Event::key(Key::Left())}, ui);
    rig.idle(60, ui);
    FLUIDO_EXPECT_EQ(sel, std::size_t(0));
}
