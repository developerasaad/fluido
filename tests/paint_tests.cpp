// Port-specific checks for the paint layer: command stream construction,
// layer flattening and the glass instance math, on real Paint data.

#include "test_harness.hpp"

#include "rendering/draw_data.hpp"

#include <fluido/paint.hpp>
#include <fluido/theme.hpp>

using namespace fluido;

namespace {

Paint& fresh_paint() {
    static Paint paint;
    paint.begin(2.0f);
    paint.layers.clear();
    paint.glass_tint = Theme::DEFAULT_GLASS_TINT();
    paint.reduce_transparency = false;
    paint.increase_contrast = false;
    return paint;
}

}  // namespace

FLUIDO_TEST(paint, fills_push_shapes_in_order) {
    Paint& paint = fresh_paint();
    paint.ensure_layer(0);
    TextEngine unused;
    Painter p(paint, unused, 0, Rect::EVERYTHING(), false);
    p.fill(rect(0.0f, 0.0f, 10.0f, 10.0f), 4.0f, Color::RED());
    p.fill(rect(0.0f, 20.0f, 10.0f, 10.0f), 4.0f, Color::RED());
    FLUIDO_EXPECT_EQ(paint.layers[0].shapes.size(), std::size_t(2));
    // Points to pixels at ppp 2.
    FLUIDO_EXPECT_EQ(paint.layers[0].shapes[0].rect[2], 20.0f);
    // Outside the clip: nothing is pushed.
    Painter clipped(paint, unused, 0, rect(0.0f, 0.0f, 1.0f, 1.0f), false);
    clipped.fill(rect(100.0f, 100.0f, 10.0f, 10.0f), 0.0f, Color::RED());
    FLUIDO_EXPECT_EQ(paint.layers[0].shapes.size(), std::size_t(2));
    // Fully transparent: nothing is pushed.
    p.fill(rect(0.0f, 0.0f, 10.0f, 10.0f), 0.0f, Color::TRANSPARENT());
    FLUIDO_EXPECT_EQ(paint.layers[0].shapes.size(), std::size_t(2));
}

FLUIDO_TEST(paint, masks_chain_through_the_painter) {
    Paint& paint = fresh_paint();
    paint.ensure_layer(0);
    TextEngine unused;
    Painter p(paint, unused, 0, Rect::EVERYTHING(), false);
    const std::uint32_t first = p.add_mask(rect(0.0f, 0.0f, 100.0f, 100.0f), 0.0f, false, Feather{});
    const std::uint32_t second = p.add_mask(rect(10.0f, 10.0f, 20.0f, 20.0f), 0.0f, false, Feather{});
    FLUIDO_EXPECT_EQ(first, std::uint32_t(1));
    FLUIDO_EXPECT_EQ(second, std::uint32_t(2));
    FLUIDO_EXPECT_EQ(paint.data.masks[1].parent, std::uint32_t(0));
    FLUIDO_EXPECT_EQ(paint.data.masks[0].rect[2], 200.0f);
    // A nested mask combines with the painter's current one.
    const std::uint32_t third = p.add_mask(rect(0.0f, 0.0f, 5.0f, 5.0f), 0.0f, false, Feather{});
    (void)third;
    FLUIDO_EXPECT_EQ(paint.data.masks[2].parent, std::uint32_t(0));
    p.with_mask(first, [&](Painter& inner) {
        const std::uint32_t nested = inner.add_mask(rect(0.0f, 0.0f, 5.0f, 5.0f), 0.0f, false, Feather{});
        FLUIDO_EXPECT_EQ(paint.data.masks[nested - 1].parent, first);
    });
    FLUIDO_EXPECT_EQ(p.mask, std::uint32_t(0));
}

FLUIDO_TEST(paint, flatten_merges_shape_runs) {
    Paint& paint = fresh_paint();
    paint.ensure_layer(0);
    TextEngine unused;
    {
        Painter p(paint, unused, 0, Rect::EVERYTHING(), false);
        p.fill(rect(0.0f, 0.0f, 10.0f, 10.0f), 0.0f, Color::WHITE());
        p.fill(rect(0.0f, 20.0f, 10.0f, 10.0f), 0.0f, Color::WHITE());
        p.glass(Glass::make(rect(0.0f, 0.0f, 40.0f, 40.0f), 8.0f, Material::REGULAR));
        p.fill(rect(0.0f, 40.0f, 10.0f, 10.0f), 0.0f, Color::WHITE());;
    }
    paint.flatten({0});
    // Two shape runs around the glass: three fills merge into one run
    // before it, and one after.
    FLUIDO_EXPECT_EQ(paint.data.cmds.size(), std::size_t(3));
    const auto& first = std::get<Cmd::Shapes>(paint.data.cmds[0].data);
    FLUIDO_EXPECT_EQ(first.end - first.start, std::uint32_t(2));
    FLUIDO_EXPECT(std::holds_alternative<Cmd::GlassCmd>(paint.data.cmds[1].data));
    FLUIDO_EXPECT_EQ(paint.data.glasses.size(), std::size_t(1));
    FLUIDO_EXPECT_EQ(paint.data.gshapes.size(), std::size_t(1));
}

FLUIDO_TEST(paint, glass_instance_math) {
    Paint& paint = fresh_paint();
    paint.ensure_layer(0);
    TextEngine unused;
    Painter p(paint, unused, 0, Rect::EVERYTHING(), false);
    // Tall enough that the curved edge fits without the depth clamp.
    Glass g = Glass::make(rect(10.0f, 10.0f, 44.0f, 30.0f), Corner::capsule(), Material::REGULAR);
    p.glass(g);
    FLUIDO_EXPECT_EQ(paint.layers[0].glasses.size(), std::size_t(1));
    const GlassInst& inst = paint.layers[0].glasses[0].first;
    // Presence 1 at the default tint: the frost and solid terms are zero,
    // so blur and face ranges come straight from the material.
    const Material& m = Material::REGULAR;
    FLUIDO_EXPECT_NEAR(inst.blur, m.blur * 2.0f, 1e-4);
    FLUIDO_EXPECT_NEAR(inst.face_lo, m.light_range.first, 1e-4);
    FLUIDO_EXPECT_NEAR(inst.face_hi, m.light_range.second, 1e-4);
    FLUIDO_EXPECT_NEAR(inst.inner_amount, m.refraction * 2.0f, 1e-3);
    // The stat key flows through for backdrop measurement.
    FLUIDO_EXPECT(!paint.layers[0].glasses[0].second.has_value());
    // Reduced transparency pushes the face towards the solid target.
    paint.reduce_transparency = true;
    paint.layers.clear();
    paint.ensure_layer(0);
    p.glass(g);
    FLUIDO_EXPECT(paint.layers[0].glasses[0].first.face_lo > m.light_range.first);
}

FLUIDO_TEST(paint, blur_below_half_point_does_nothing) {
    Paint& paint = fresh_paint();
    paint.ensure_layer(0);
    TextEngine unused;
    Painter p(paint, unused, 0, Rect::EVERYTHING(), false);
    p.blur(rect(0.0f, 0.0f, 30.0f, 30.0f), 0.0f, 0.4f);
    FLUIDO_EXPECT(paint.layers[0].glasses.empty());
    p.blur(rect(0.0f, 0.0f, 30.0f, 30.0f), 0.0f, 4.0f);
    FLUIDO_EXPECT_EQ(paint.layers[0].glasses.size(), std::size_t(1));
    // A pure blur material: no bend, no rim, no shadow.
    const GlassInst& inst = paint.layers[0].glasses[0].first;
    FLUIDO_EXPECT_EQ(inst.inner_amount, 0.0f);
    FLUIDO_EXPECT_EQ(inst.rim, 0.0f);
    FLUIDO_EXPECT_EQ(inst.shadow, 0.0f);
    FLUIDO_EXPECT_NEAR(inst.blur, 4.0f * 2.0f, 1e-4);
}
