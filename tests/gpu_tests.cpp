// Ports of the upstream gpu/mod.rs unit tests: pass planning, captures,
// damage tracking, half-resolution insides and the automatic quality step.

#include "test_harness.hpp"

#include "rendering/gpu_planner.hpp"

#include <array>
#include <cstring>
#include <tuple>

using namespace fluido;
using namespace fluido::gpu;

namespace {

void glass_at(DrawData& data, float x, bool probe) {
    GlassInst g{};
    g.clip = {-1e6f, -1e6f, 1e6f, 1e6f};
    g.shape_start = static_cast<std::uint32_t>(data.gshapes.size());
    g.shape_count = 1;
    GShapeInst s{};
    s.center = {x, 50.0f};
    s.half = {20.0f, 20.0f};
    g.bounds = {x - 20.0f, 30.0f, x + 20.0f, 70.0f};
    data.gshapes.push_back(s);
    std::uint32_t p = 0xFFFFFFFFu;
    if (probe) {
        data.probes.emplace_back(1, std::array<float, 4>{});
        p = static_cast<std::uint32_t>(data.probes.size()) - 1;
    }
    data.cmds.push_back(Cmd{Cmd::GlassCmd{static_cast<std::uint32_t>(data.glasses.size()), p}});
    data.glasses.push_back(g);
}

void shape_at(DrawData& data, float x, float w) {
    ShapeInst s{};
    s.rect = {x, 45.0f, x + w, 55.0f};
    s.clip = {-1e6f, -1e6f, 1e6f, 1e6f};
    const auto at = static_cast<std::uint32_t>(data.shapes.size());
    data.shapes.push_back(s);
    data.cmds.push_back(Cmd{Cmd::Shapes{at, at + 1, ImageId(0)}});
}

const Px SCREEN = Px{0.0f, 0.0f, 400.0f, 400.0f};

Plan plan(const DrawData& d) {
    Grid grid;
    return plan_passes(d, SCREEN, grid);
}

std::vector<std::uint32_t> probes(const Pass& p) {
    std::vector<std::uint32_t> out;
    for (const GlassUse& u : p.glass) {
        if (u.probe != 0xFFFFFFFFu) {
            out.push_back(u.probe);
        }
    }
    return out;
}

bool items_are(const Pass& p, std::initializer_list<std::pair<bool, std::uint32_t>> want) {
    if (p.items.size() != want.size()) {
        return false;
    }
    std::size_t i = 0;
    for (const auto& w : want) {
        const Item& item = p.items[i++];
        if (w.first) {
            if (!item.is_glass() || item.glass_index() != w.second) {
                return false;
            }
        } else {
            if (item.is_glass()) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace

FLUIDO_TEST(gpu, only_large_blurred_glass_has_an_inside_at_half_resolution) {
    DrawData d;
    d.ppp = 1.0f;
    glass_at(d, 200.0f, false);
    const auto sized = [](DrawData& data, float half, float blur) {
        data.gshapes[0].half = {half, half};
        data.gshapes[0].radius = {12.0f, 12.0f};
        data.glasses[0].blur = blur;
        data.glasses[0].opacity = 1.0f;
        data.glasses[0].inner_height = 10.0f;
        data.glasses[0].rim_width = 1.0f;
    };
    sized(d, 150.0f, 10.0f);
    const auto r = interior(d, d.glasses[0], 1.0f);
    FLUIDO_EXPECT(r.has_value());
    if (r) {
        // Whole pixels, inside the body by the curved edge and the rim.
        FLUIDO_EXPECT_EQ(r->x0, std::round(r->x0));
        FLUIDO_EXPECT(r->x0 >= 50.0f + 10.0f + 8.0f && r->x1 <= 350.0f - 18.0f);
    }
    // Clear glass shows sharp content through its middle.
    sized(d, 150.0f, 1.0f);
    FLUIDO_EXPECT(!interior(d, d.glasses[0], 1.0f).has_value());
    // A button is too small to gain from it.
    sized(d, 30.0f, 10.0f);
    FLUIDO_EXPECT(!interior(d, d.glasses[0], 1.0f).has_value());
}

FLUIDO_TEST(gpu, automatic_quality_steps_down_on_slow_frames_and_back_up_with_room) {
    AutoQuality q;
    const float over = AUTO_BUDGET_MS + 4.0f;
    // One slow frame is not enough.
    FLUIDO_EXPECT(!q.feed(over));
    FLUIDO_EXPECT(!q.feed(over));
    FLUIDO_EXPECT(q.feed(over));
    FLUIDO_EXPECT_EQ(q.step, std::uint32_t(1));
    // A frame within the budget restarts the count.
    q.feed(over);
    q.feed(over);
    q.feed(AUTO_BUDGET_MS - 1.0f);
    FLUIDO_EXPECT(!q.feed(over));
    // Frames with little room keep the step; plenty of room brings it back.
    for (int i = 0; i < 500; ++i) {
        q.feed(AUTO_BUDGET_MS * 0.8f);
    }
    FLUIDO_EXPECT_EQ(q.step, std::uint32_t(1));
    const float fast = AUTO_BUDGET_MS * 0.3f;
    std::uint32_t ups = 0;
    for (std::uint32_t i = 0; i < AUTO_UNDER; ++i) {
        ups += q.feed(fast) ? 1 : 0;
    }
    FLUIDO_EXPECT_EQ(ups, std::uint32_t(1));
    FLUIDO_EXPECT_EQ(q.step, std::uint32_t(0));
}

FLUIDO_TEST(gpu, halving_averages_and_stops_at_one_pixel) {
    const std::uint8_t src[] = {0, 0, 0, 255, 200, 100, 50, 255};
    const auto [w, h, px] = halve(src, 2, 1);
    FLUIDO_EXPECT_EQ(w, std::uint32_t(1));
    FLUIDO_EXPECT_EQ(h, std::uint32_t(1));
    FLUIDO_EXPECT_EQ(px.size(), std::size_t(4));
    FLUIDO_EXPECT_EQ(px[0], std::uint8_t(100));
    FLUIDO_EXPECT_EQ(px[1], std::uint8_t(50));
    FLUIDO_EXPECT_EQ(px[2], std::uint8_t(25));
    FLUIDO_EXPECT_EQ(px[3], std::uint8_t(255));
}

FLUIDO_TEST(gpu, separate_glass_shares_one_capture) {
    DrawData d;
    d.ppp = 1.0f;
    glass_at(d, 50.0f, true);
    glass_at(d, 150.0f, true);
    const Plan p = plan(d);
    FLUIDO_EXPECT_EQ(p.passes.size(), std::size_t(2));
    const std::vector<std::uint32_t> got = probes(p.passes[1]);
    FLUIDO_EXPECT_EQ(got.size(), std::size_t(2));
    if (got.size() == 2) {
        FLUIDO_EXPECT_EQ(got[0], std::uint32_t(0));
        FLUIDO_EXPECT_EQ(got[1], std::uint32_t(1));
    }
}

FLUIDO_TEST(gpu, stacked_glass_gets_its_own_capture) {
    DrawData d;
    d.ppp = 1.0f;
    glass_at(d, 50.0f, true);
    glass_at(d, 55.0f, true);
    const Plan p = plan(d);
    FLUIDO_EXPECT_EQ(p.passes.size(), std::size_t(3));
    FLUIDO_EXPECT_EQ(probes(p.passes[1]), std::vector<std::uint32_t>{0});
    FLUIDO_EXPECT_EQ(probes(p.passes[2]), std::vector<std::uint32_t>{1});
}

FLUIDO_TEST(gpu, offscreen_glass_costs_nothing) {
    DrawData d;
    d.ppp = 1.0f;
    glass_at(d, -500.0f, true);
    glass_at(d, 50.0f, true);
    const Plan p = plan(d);
    FLUIDO_EXPECT_EQ(p.passes.size(), std::size_t(2));
    FLUIDO_EXPECT_EQ(probes(p.passes[1]), std::vector<std::uint32_t>{1});
}

FLUIDO_TEST(gpu, track_and_thumb_pairs_do_not_chain) {
    // Track, thumb, track, thumb: later tracks move before all thumbs.
    DrawData d;
    d.ppp = 1.0f;
    for (float x : {60.0f, 200.0f, 340.0f}) {
        shape_at(d, x - 40.0f, 80.0f);
        glass_at(d, x, true);
    }
    FLUIDO_EXPECT_EQ(plan(d).passes.size(), std::size_t(2));
}

FLUIDO_TEST(gpu, label_stays_above_its_glass) {
    DrawData d;
    d.ppp = 1.0f;
    glass_at(d, 50.0f, true);
    shape_at(d, 45.0f, 10.0f);
    const Plan p = plan(d);
    FLUIDO_EXPECT(p.passes.size() >= 2);
    if (p.passes.size() >= 2) {
        FLUIDO_EXPECT(items_are(
            p.passes[1], {{true, 0}, {false, 0}}));
    }
}

FLUIDO_TEST(gpu, far_apart_glass_gets_separate_captures) {
    DrawData d;
    d.ppp = 1.0f;
    glass_at(d, 50.0f, true);
    glass_at(d, 350.0f, true);
    const Plan p = plan(d);
    std::vector<Capture> caps;
    for (const GlassUse& u : p.passes[1].glass) {
        add_capture(caps, Capture{u.reads, u.first});
    }
    FLUIDO_EXPECT_EQ(caps.size(), std::size_t(2));
}

FLUIDO_TEST(gpu, damage_covers_what_changed_and_the_glass_that_sees_it) {
    const Px screen{0.0f, 0.0f, 1024.0f, 512.0f};
    const auto frame = [](float x) {
        DrawData d;
        d.ppp = 1.0f;
        shape_at(d, x, 10.0f);
        glass_at(d, 600.0f, true);
        return d;
    };
    Damage damage;
    const auto find = [&](const DrawData& d) {
        Grid grid;
        const auto found = damage.find(d, plan_passes(d, screen, grid), screen);
        std::optional<Px> area;
        if (found) {
            area = *found;
        }
        return std::make_pair(area, damage.dirty);
    };
    // The first frame is drawn in full.
    {
        const auto [area, dirty] = find(frame(100.0f));
        FLUIDO_EXPECT(area.has_value());
        if (area) {
            FLUIDO_EXPECT_EQ(area->area(), screen.area());
        }
        FLUIDO_EXPECT_EQ(dirty, std::vector<bool>{true});
    }
    // Nothing changed.
    {
        const auto [area, dirty] = find(frame(100.0f));
        FLUIDO_EXPECT(!area.has_value());
        (void)dirty;
    }
    // The shape moved, far from the glass: only its tiles, and the glass
    // keeps its backdrop.
    {
        const auto [area, dirty] = find(frame(110.0f));
        FLUIDO_EXPECT(area.has_value());
        if (area) {
            FLUIDO_EXPECT(area->x0 <= 100.0f && area->x1 >= 121.0f && area->x1 < 400.0f);
        }
        FLUIDO_EXPECT_EQ(dirty, std::vector<bool>{false});
    }
    // It moved under what the glass reads: the glass reads again, and all
    // it reads is drawn again.
    {
        const auto [area, dirty] = find(frame(570.0f));
        FLUIDO_EXPECT_EQ(dirty, std::vector<bool>{true});
        if (area) {
            FLUIDO_EXPECT(area->x0 <= 570.0f && area->x1 >= 620.0f);
        }
    }
}

FLUIDO_TEST(gpu, a_label_on_glass_does_not_make_it_read_again) {
    const Px screen{0.0f, 0.0f, 1024.0f, 512.0f};
    // Glass with a label drawn over it, in a later pass.
    const auto frame = [](float shade) {
        DrawData d;
        d.ppp = 1.0f;
        glass_at(d, 600.0f, true);
        shape_at(d, 595.0f, 10.0f);
        d.shapes.back().color = {shade, 0.0f, 0.0f, 1.0f};
        return d;
    };
    Damage damage;
    const auto find = [&](const DrawData& d) {
        Grid grid;
        const auto found = damage.find(d, plan_passes(d, screen, grid), screen);
        std::optional<Px> area;
        if (found) {
            area = *found;
        }
        return std::make_pair(area, damage.dirty);
    };
    (void)find(frame(0.0f));
    const auto [area, dirty] = find(frame(1.0f));
    FLUIDO_EXPECT(area.has_value());
    FLUIDO_EXPECT_EQ(dirty, std::vector<bool>{false});
}

FLUIDO_TEST(gpu, blurred_glass_skips_the_sharp_copy) {
    GlassInst g{};
    // Clear glass reads the sharp backdrop.
    g.blur = 1.0f;
    FLUIDO_EXPECT_EQ(first_level(g, std::nullopt), std::uint32_t(0));
    // Blurred glass does not, even with a lens.
    g.blur = 6.0f;
    g.inner_amount = 4.0f;
    FLUIDO_EXPECT_EQ(first_level(g, std::nullopt), std::uint32_t(1));
    FLUIDO_EXPECT_EQ(
        first_level(g, std::array<float, 4>{0.0f, 0.0f, 40.0f, 40.0f}), std::uint32_t(1));
    // A small measured rectangle reads the sharp level.
    FLUIDO_EXPECT_EQ(
        first_level(g, std::array<float, 4>{0.0f, 0.0f, 10.0f, 10.0f}), std::uint32_t(0));
    // A capture shared with clear glass keeps the copy.
    std::vector<Capture> caps;
    add_capture(caps, Capture{Px::make({0.0f, 0.0f, 100.0f, 100.0f}), 1});
    add_capture(caps, Capture{Px::make({90.0f, 0.0f, 200.0f, 100.0f}), 0});
    FLUIDO_EXPECT_EQ(caps.size(), std::size_t(1));
    FLUIDO_EXPECT_EQ(caps[0].first, std::uint32_t(0));
}

FLUIDO_TEST(gpu, shape_between_two_glasses_is_refracted) {
    DrawData d;
    d.ppp = 1.0f;
    glass_at(d, 50.0f, true);
    shape_at(d, 45.0f, 10.0f);
    glass_at(d, 50.0f, true);
    const Plan p = plan(d);
    FLUIDO_EXPECT_EQ(p.passes.size(), std::size_t(3));
    if (p.passes.size() == 3) {
        FLUIDO_EXPECT(items_are(p.passes[2], {{true, 1}}));
    }
}
