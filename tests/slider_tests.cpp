// Ports of the upstream interaction tests for the slider, toggle and
// segmented controls (tests/interaction.rs excerpts).

#include "test_harness.hpp"

#include "interaction_rig.hpp"

#include <fluido/ui.hpp>
#include <fluido/widgets/controls.hpp>
#include <fluido/widgets/slider.hpp>

using namespace fluido;
using fluido::test::Rig;
using fluido::test::page;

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
