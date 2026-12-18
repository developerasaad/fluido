// Port of the upstream window interaction test
// (controls_stay_put_inside_a_dragged_window).

#include "test_harness.hpp"

#include "rendering/draw_data.hpp"

#include <fluido/context.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/controls.hpp>
#include <fluido/widgets/slider.hpp>
#include <fluido/widgets/window.hpp>

#include <cmath>
#include <vector>

using namespace fluido;

namespace {

std::vector<float> window_frame(
    Context& ctx, double& t, const std::vector<Event>& ev, float& value, bool& on,
    std::size_t& seg) {
    t += 1.0 / 60.0;
    ctx.begin_frame(vec2(900.0f, 700.0f), 1.0f, t, ev);
    Window("W").set_pos(vec2(100.0f, 100.0f)).set_width(300.0f).show(ctx, [&](Ui& ui) {
        Slider slider(&value, 0.0f, 1.0f);
        ui.add(slider);
        Toggle toggle(on);
        toggle.set_label("Toggle");
        ui.add(toggle);
        const std::vector<std::string_view> seg_labels = {"One", "Two", "Three"};
        Segmented segmented(&seg, seg_labels);
        ui.add(segmented);
    });
    ctx.end_frame();
    const DrawData& d = ctx.paint().data;
    const auto x = [&](std::size_t g) {
        return d.gshapes[d.glasses[g].shape_start].center[0];
    };
    std::vector<float> out;
    out.reserve(d.glasses.size());
    for (std::size_t g = 0; g < d.glasses.size(); ++g) {
        out.push_back(x(g) - x(0));
    }
    return out;
}

}  // namespace

FLUIDO_TEST(interaction, controls_stay_put_inside_a_dragged_window) {
    Context ctx;
    double t = 0.0;
    float value = 0.4f;
    bool on = true;
    std::size_t seg = 1;
    std::vector<std::vector<float>> offsets;
    for (int i = 0; i < 120; ++i) {
        (void)window_frame(ctx, t, {}, value, on, seg);
    }
    (void)window_frame(ctx, t, {Event::pointer_moved(vec2(200.0f, 120.0f))}, value, on, seg);
    (void)window_frame(ctx, t, {Event::pointer_down()}, value, on, seg);
    for (int i = 0; i < 40; ++i) {
        // Fast, changing direction.
        const float x = 200.0f + 260.0f * std::abs(std::sin(i * 0.35f));
        const float y = 120.0f + static_cast<float>(i) * 6.0f;
        offsets.push_back(
            window_frame(ctx, t, {Event::pointer_moved(vec2(x, y))}, value, on, seg));
    }
    FLUIDO_EXPECT_EQ(offsets[0].size(), std::size_t(4));
    for (const auto& o : offsets) {
        for (std::size_t i = 0; i < o.size() && i < offsets[0].size(); ++i) {
            FLUIDO_EXPECT(std::abs(o[i] - offsets[0][i]) <= 1.01f);
        }
    }
}
