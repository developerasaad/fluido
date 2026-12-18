// Ports of the animation unit tests of rust-glass (animation.rs).

#include "test_harness.hpp"

#include <fluido/animation.hpp>

using namespace fluido;

FLUIDO_TEST(animation, first_step_snaps) {
    Spring s;
    FLUIDO_EXPECT(!s.step(5.0f, Tuning::PRESS(), 0.016f));
    FLUIDO_EXPECT_EQ(s.value, 5.0f);
}

FLUIDO_TEST(animation, frame_rate_independent) {
    const auto run = [](float dt, int n) {
        Spring s = Spring::make(0.0f);
        for (int i = 0; i < n; ++i) {
            s.step(1.0f, Tuning::PRESS(), dt);
        }
        return s.value;
    };
    FLUIDO_EXPECT_NEAR(run(1.0f / 60.0f, 12), run(1.0f / 240.0f, 48), 1e-3);
}

FLUIDO_TEST(animation, settles_and_overshoots_only_when_underdamped) {
    const auto peak = [](const Tuning& t) {
        Spring s = Spring::make(0.0f);
        float p = 0.0f;
        for (int i = 0; i < 400; ++i) {
            s.step(1.0f, t, 1.0f / 120.0f);
            p = p > s.value ? p : s.value;
        }
        FLUIDO_EXPECT_EQ(s.value, 1.0f);
        return p;
    };
    FLUIDO_EXPECT(peak(Tuning::PRESS()) > 1.02f);
    FLUIDO_EXPECT(peak(Tuning::SNAP()) <= 1.0001f);
}

FLUIDO_TEST(animation, stops_when_the_rest_is_invisible) {
    // Every frame after a spring stops would have moved it by less than its
    // precision.
    const Tuning tunings[] = {
        Tuning::SNAP(),
        Tuning::SMOOTH(),
        Tuning::PRESS(),
        Tuning::BOUNCY(),
    };
    for (const Tuning& tuning : tunings) {
        Spring s = Spring::make(0.0f);
        int frames = 0;
        while (s.step(1.0f, tuning, 1.0f / 60.0f)) {
            ++frames;
        }
        FLUIDO_EXPECT(frames < 120);
        Spring free = Spring::make(0.0f);
        float worst = 0.0f;
        for (int i = 0; i < 600; ++i) {
            free.step_within(1.0f, tuning, 1.0f / 60.0f, 0.0f);
            if (i >= frames) {
                worst = worst > std::abs(free.value - 1.0f) ? worst : std::abs(free.value - 1.0f);
            }
        }
        FLUIDO_EXPECT(worst < Spring::PRECISION);
    }
}

FLUIDO_TEST(animation, survives_huge_frames) {
    Spring s = Spring::make(0.0f);
    s.step(100.0f, Tuning::BOUNCY(), 5.0f);
    FLUIDO_EXPECT_NEAR(s.value, 100.0f, 1.0);
}
