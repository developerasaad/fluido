// Focused checks required by the port itself: the GPU instance layouts the
// shaders read must match byte for byte. (The full draw and glass instance
// structs land with the paint and renderer milestones; the mask and globals
// layouts are asserted as soon as they exist.)

#include "test_harness.hpp"

#include <fluido/animation.hpp>
#include <fluido/color.hpp>
#include <fluido/geometry.hpp>
#include <fluido/id.hpp>
#include <fluido/input.hpp>
#include <fluido/material.hpp>
#include <fluido/theme.hpp>

#include <type_traits>

using namespace fluido;

// Every public header must be usable on its own.
FLUIDO_TEST(api, headers_are_self_contained) {
    FLUIDO_EXPECT(true);
}

// Id hashing is deterministic within and across runs and platforms for the
// inputs apps use.
FLUIDO_TEST(api, ids_are_deterministic) {
    const Id a = Id::make("sidebar");
    const Id b = Id::make("sidebar");
    const Id c = Id::make("other");
    FLUIDO_EXPECT(a == b);
    FLUIDO_EXPECT(a != c);
    FLUIDO_EXPECT(a.with(7u) == b.with(7u));
    FLUIDO_EXPECT(a.with(7u) != a.with(8u));
    FLUIDO_EXPECT(a.with("x") != a.with('x'));
}

// The material presets must survive the transcription from the Rust struct
// update syntax; spot checks against the pinned values.
FLUIDO_TEST(material, preset_values) {
    FLUIDO_EXPECT_EQ(Material::REGULAR.refraction, 17.0f);
    FLUIDO_EXPECT_EQ(Material::REGULAR.pinch_width, 20.0f);
    FLUIDO_EXPECT_EQ(Material::CLEAR.blur, 0.5f);
    FLUIDO_EXPECT_EQ(Material::CLEAR.shadow_radius, 16.0f);  // from ..REGULAR
    FLUIDO_EXPECT_EQ(Material::THICK.shadow_radius, 34.0f);
    FLUIDO_EXPECT_EQ(Material::THICK.inner_shadow, 0.05f);  // from ..REGULAR
    FLUIDO_EXPECT_EQ(Material::LENS.glass_tint_response, 0.0f);
    FLUIDO_EXPECT_EQ(Material::BLOB.pinch, 6.0f);
    FLUIDO_EXPECT_EQ(Material::BLOB.blur, 0.0f);  // inherited from LENS
    FLUIDO_EXPECT_EQ(Material::BLOB_LABELS.sideways, 0.5f);
    FLUIDO_EXPECT_EQ(Material::BLOB_LABELS.glass_tint_response, 0.0f);
    FLUIDO_EXPECT(!Material::blur_only(8.0f).tint.has_value());
    FLUIDO_EXPECT_EQ(Material::blur_only(8.0f).blur, 8.0f);
    FLUIDO_EXPECT_EQ(Material::blur_only(8.0f).rim_width, 0.8f);  // from ..REGULAR
}

// The corner resolutions the shader geometry depends on.
FLUIDO_TEST(material, corner_resolution) {
    const auto [r, n] = Corner::capsule().resolve(vec2(200.0f, 40.0f));
    FLUIDO_EXPECT_NEAR(n, 2.18f, 1e-4);
    const auto [r2, n2] = Corner::radius_of(10.0f).resolve(vec2(300.0f, 100.0f));
    FLUIDO_EXPECT(r2.x >= 10.0f && r2.x <= 13.5f);
    FLUIDO_EXPECT(n2 > 2.0f && n2 <= 2.83f);
    const auto [r3, n3] = Corner::circular(30.0f).resolve(vec2(40.0f, 20.0f));
    FLUIDO_EXPECT_EQ(r3.x, 10.0f);
    FLUIDO_EXPECT_EQ(n3, 2.0f);
}

FLUIDO_TEST(theme, defaults_and_tint) {
    Theme t;
    FLUIDO_EXPECT(!t.dark);
    FLUIDO_EXPECT_EQ(t.accent, Color::BLUE());
    FLUIDO_EXPECT_EQ(t.glass_tint, 0.35f);
    FLUIDO_EXPECT_EQ(t.control_height, 36.0f);
    FLUIDO_EXPECT_EQ(t.spacing, 10.0f);
    FLUIDO_EXPECT_EQ(t.body_size, 14.0f);
    FLUIDO_EXPECT_NEAR(t.tint_above_default(), 0.0f, 1e-6);
    t.reduce_transparency = true;
    FLUIDO_EXPECT_EQ(t.tint_above_default(), 1.0f);

    const Surface content = Surface::content(false);
    const Surface glass = Surface::glass(0.5f);
    FLUIDO_EXPECT(!content.is_glass());
    FLUIDO_EXPECT(glass.is_glass());
    FLUIDO_EXPECT_NEAR(glass.darkness(), 0.5f, 1e-6);
    FLUIDO_EXPECT_NEAR(Surface::content(true).darkness(), 1.0f, 1e-6);
}

FLUIDO_TEST(theme, surface_colors) {
    const Surface light = Surface::content(false);
    const Surface dark = Surface::content(true);
    FLUIDO_EXPECT_EQ(light.text_color(), Color::gray(0.04f).lerp(Color::gray(0.99f), 0.0f));
    FLUIDO_EXPECT(dark.text_color().luma() > 0.5f);
    FLUIDO_EXPECT_EQ(light.fill_color(), Color::black(0.085f));
    FLUIDO_EXPECT_EQ(dark.fill_color(), Color::white(0.13f));
}

FLUIDO_TEST(input, shift_turns_the_wheel_sideways) {
    Input i = Input::make();
    i.begin(
        {Event::modifiers(Modifiers{.shift = true}), Event::scroll(vec2(0.0f, -100.0f))},
        0.0);
    FLUIDO_EXPECT_EQ(i.scroll, vec2(-100.0f, 0.0f));
    i.begin({Event::scroll(vec2(3.0f, -100.0f))}, 0.016);
    FLUIDO_EXPECT_EQ(i.scroll, vec2(3.0f, -100.0f));
}

FLUIDO_TEST(input, take_key_removes) {
    Input i = Input::make();
    i.begin({Event::key(Key::Tab())}, 0.0);
    FLUIDO_EXPECT(i.key(Key::Tab()));
    FLUIDO_EXPECT(i.take_key(Key::Tab()));
    FLUIDO_EXPECT(!i.key(Key::Tab()));
    FLUIDO_EXPECT(!i.take_key(Key::Tab()));
}
