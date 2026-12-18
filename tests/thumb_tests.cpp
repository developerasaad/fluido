#include "test_harness.hpp"

#include <fluido/ui.hpp>
#include <fluido/widgets/thumb.hpp>
#include <fluido/widgets/press.hpp>

using namespace fluido;

FLUIDO_TEST(thumb, area_is_conserved_once_lifted) {
    // Port of the upstream thumb test.
    Context ctx;
    Thumb d;
    const float dt = 1.0f / 60.0f;
    std::vector<Vec2> sizes;
    for (int i = 0; i < 120; ++i) {
        const float t = i * dt;
        ctx.begin_frame(vec2(800.0f, 200.0f), 1.0f, t, {});
        const float target = 200.0f + 120.0f * std::sin(t * 6.0f);
        const ThumbFrame f = d.step(
            ctx, target, Tuning::make(0.085f, 0.95f), true, vec2(37.0f, 24.0f), vec2(50.0f, 34.0f));
        ctx.end_frame();
        sizes.push_back(f.size);
    }
    for (std::size_t i = 60; i < sizes.size(); ++i) {
        const float area = sizes[i].x * sizes[i].y / (50.0f * 34.0f);
        FLUIDO_EXPECT_NEAR(area, 1.0f, 0.02);
    }
}

FLUIDO_TEST(thumb, rubber_never_exceeds_its_limit) {
    for (const float d : {-10000.0f, -10.0f, 0.0f, 3.0f, 100000.0f}) {
        FLUIDO_EXPECT(std::abs(rubber_band(d, 12.0f)) <= 12.0f);
    }
}

