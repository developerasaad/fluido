#include "test_harness.hpp"

#include <fluido/ui.hpp>
#include <fluido/widgets/thumb.hpp>
#include <fluido/widgets/press.hpp>

using namespace fluido;

FLUIDO_TEST(thumb, area_is_conserved_once_lifted) {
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

FLUIDO_TEST(thumb, turning_around_stretches_and_squeezes) {
    Context ctx;
    Thumb d;
    const float dt = 1.0f / 60.0f;
    std::vector<Vec2> sizes;
    for (int i = 0; i < 240; ++i) {
        const float t = i * dt;
        ctx.begin_frame(vec2(800.0f, 200.0f), 1.0f, t, {});
        const float target = 200.0f + 120.0f * std::sin(t * 6.0f);
        const ThumbFrame f = d.step(
            ctx, target, Tuning::make(0.085f, 0.95f), true, vec2(37.0f, 24.0f), vec2(50.0f, 34.0f));
        ctx.end_frame();
        sizes.push_back(f.size);
    }
    float max_w = 0.0f;
    float min_w = 1e9f;
    for (std::size_t i = 120; i < sizes.size(); ++i) {
        max_w = std::max(max_w, sizes[i].x);
        min_w = std::min(min_w, sizes[i].x);
    }
    FLUIDO_EXPECT(max_w > 52.0f && min_w < 48.0f);
    FLUIDO_EXPECT(max_w < 50.0f * 1.17f && min_w > 50.0f * 0.83f);
}

FLUIDO_TEST(thumb, blob_stretches_and_settles_without_a_wobble) {
    // The iOS 27 blob keeps its area as it stretches, and is round again
    // a moment after it stops.
    Context ctx;
    Thumb d;
    const Vec2 lifted = vec2(116.0f, 82.0f);
    Vec2 lo = lifted;
    Vec2 hi = lifted;
    std::optional<int> settled_at;
    for (int i = 0; i < 240; ++i) {
        const float t = static_cast<float>(i) / 60.0f;
        ctx.begin_frame(vec2(800.0f, 200.0f), 1.0f, t, {});
        // Two quick sweeps, then a stop at frame 120.
        const float x = i < 120 ? 200.0f + 150.0f * std::sin(t * 6.0f)
                                 : 200.0f + 150.0f * std::sin(2.0f * 6.0f);
        const ThumbFrame f = d.step_flex(
            ctx, x, Tuning::make(0.14f, 0.88f), true, vec2(86.0f, 54.0f), lifted,
            ThumbFlex::BLOB);
        ctx.end_frame();
        if (i >= 30 && i < 120) {
            lo = lo.min(f.size);
            hi = hi.max(f.size);
            const float area = f.size.x * f.size.y / (lifted.x * lifted.y);
            FLUIDO_EXPECT_NEAR(area, 1.0f, 0.02);
        }
        // The last frame it is still out of shape.
        if (i >= 120 && (f.size - lifted).length() >= 1.0f) {
            settled_at = i - 120;
        }
    }
    FLUIDO_EXPECT(hi.x - lo.x > 10.0f);
    FLUIDO_EXPECT(hi.x < lifted.x * 1.25f && lo.y > lifted.y * 0.8f);
    const int settled = settled_at.value_or(0);
    FLUIDO_EXPECT(settled < 24);
}

FLUIDO_TEST(thumb, rubber_never_exceeds_its_limit) {
    for (const float d : {-10000.0f, -10.0f, 0.0f, 3.0f, 100000.0f}) {
        FLUIDO_EXPECT(std::abs(rubber_band(d, 12.0f)) <= 12.0f);
    }
}

