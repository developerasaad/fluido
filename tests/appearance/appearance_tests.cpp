// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Appearance domain tests (IMPLEMENTATION.txt 9.4): the palette token
// values of DESIGN.txt 4.3, the documented contrast targets of 4.4 on the
// opaque role pairs, density/radii/spacing/typography tables of 5.2/6.2/
// 6.3/6.4, the preference validation, the custom accent pair resolution,
// the optical strength response of 7.3 and the reduced-transparency and
// increased-contrast recipe enforcement.

#include "test_harness.hpp"

#include <cmath>

#include <fluido/appearance/appearance.hpp>
#include <fluido/appearance/preferences.hpp>
#include <fluido/foundation/color.hpp>

using namespace fluido;

namespace {

void palette_token_values() {
    const AppearanceSnapshot light = AppearanceSnapshot::resolve(
        AppearancePreferences{}, 1);
    const AppearanceSnapshot dark = AppearanceSnapshot::resolve(
        [] {
            AppearancePreferences p;
            p.color_appearance = ColorAppearance::Dark;
            return p;
        }(),
        2);

    CHECK(!light.is_dark());
    CHECK(dark.is_dark());

    // Encoded bytes of the authored palette (DESIGN.txt 4.3).
    const Srgb8 canvas = light.colors().canvas.to_srgb8();
    CHECK_EQ(canvas.r, 0xF3);
    CHECK_EQ(canvas.g, 0xF5);
    CHECK_EQ(canvas.b, 0xF8);
    const Srgb8 accent = light.colors().accent.to_srgb8();
    CHECK_EQ(accent.r, 0x3F);
    CHECK_EQ(accent.g, 0x51);
    CHECK_EQ(accent.b, 0xB5);
    const Srgb8 dark_canvas = dark.colors().canvas.to_srgb8();
    CHECK_EQ(dark_canvas.r, 0x16);
    CHECK_EQ(dark_canvas.g, 0x1B);
    CHECK_EQ(dark_canvas.b, 0x24);
    const Srgb8 dark_accent = dark.colors().accent.to_srgb8();
    CHECK_EQ(dark_accent.r, 0xA5);
    CHECK_EQ(dark_accent.g, 0xB1);
    CHECK_EQ(dark_accent.b, 0xFF);
    const Srgb8 track = light.colors().track.to_srgb8();
    CHECK_EQ(track.r, 0x71);
    CHECK_EQ(track.g, 0x7E);
    CHECK_EQ(track.b, 0x91);
}

double role_ratio(const Color& a, const Color& b) {
    return Color::contrast_ratio(a, b);
}

void documented_contrast_targets() {
    const AppearanceSnapshot light = AppearanceSnapshot::resolve(
        AppearancePreferences{}, 1);
    const AppearanceSnapshot dark = AppearanceSnapshot::resolve(
        [] {
            AppearancePreferences p;
            p.color_appearance = ColorAppearance::Dark;
            return p;
        }(),
        2);
    // The reference arithmetic of DESIGN.txt 4.4 (computed on the encoded
    // palette converted to relative luminance).
    CHECK_NEAR(
        role_ratio(light.colors().text_primary, light.colors().canvas),
        13.85, 0.01);
    CHECK_NEAR(role_ratio(dark.colors().text_primary, dark.colors().canvas),
               15.67, 0.01);
    CHECK_NEAR(
        role_ratio(light.colors().text_secondary, light.colors().surface),
        7.44, 0.01);
    CHECK_NEAR(
        role_ratio(light.colors().text_on_accent, light.colors().accent),
        6.87, 0.01);
    CHECK_NEAR(role_ratio(dark.colors().text_on_accent, dark.colors().accent),
               7.41, 0.01);
    // Ordinary enabled foreground text on its own surface reaches the
    // 4.5:1 target everywhere; secondary text on the dark surface passes
    // as well.
    CHECK(role_ratio(light.colors().text_primary, light.colors().surface) >
          4.5);
    CHECK(role_ratio(dark.colors().text_primary, dark.colors().surface) >
          4.5);
    CHECK(role_ratio(dark.colors().text_secondary, dark.colors().surface) >
          4.5);
    CHECK(role_ratio(light.colors().text_on_selection,
                     light.colors().selection) > 4.5);
    CHECK(role_ratio(dark.colors().text_on_selection,
                     dark.colors().selection) > 4.5);
    // Meaningful non-text boundaries: the interactive border reaches
    // 3:1 against the surface in both appearances.
    CHECK(role_ratio(light.colors().border_interactive,
                     light.colors().surface) > 3.0);
    CHECK(role_ratio(dark.colors().border_interactive,
                     dark.colors().surface) > 3.0);
    CHECK(role_ratio(light.colors().focus, light.colors().canvas) > 3.0);
    CHECK(role_ratio(dark.colors().focus, dark.colors().canvas) > 3.0);
}

void density_and_tokens() {
    const AppearanceSnapshot regular = AppearanceSnapshot::resolve(
        AppearancePreferences{}, 1);
    CHECK_EQ(regular.density().control_height, 32.0F);
    CHECK_EQ(regular.density().control_padding_inline, 11.0F);
    CHECK_EQ(regular.density().toolbar_band_minimum, 44.0F);
    CHECK_EQ(regular.density().scroll_thumb_hit_width, 14.0F);

    const AppearanceSnapshot compact = AppearanceSnapshot::resolve(
        [] {
            AppearancePreferences p;
            p.density = Density::Compact;
            return p;
        }(),
        2);
    CHECK_EQ(compact.density().control_height, 28.0F);
    CHECK_EQ(compact.density().menu_item_height_minimum, 26.0F);
    CHECK_EQ(compact.density().toolbar_band_minimum, 40.0F);

    const AppearanceSnapshot comfortable = AppearanceSnapshot::resolve(
        [] {
            AppearancePreferences p;
            p.density = Density::Comfortable;
            return p;
        }(),
        3);
    CHECK_EQ(comfortable.density().control_height, 38.0F);
    CHECK_EQ(comfortable.density().panel_content_inset, 20.0F);

    CHECK_EQ(regular.radii().control, 7.0F);
    CHECK_EQ(regular.radii().popup_menu, 12.0F);
    CHECK_EQ(regular.radii().floating_panel, 16.0F);
    CHECK_EQ(regular.spacing().hair, 2.0F);
    CHECK_EQ(regular.spacing().inset, 16.0F);
    CHECK_EQ(regular.spacing().generous, 32.0F);

    // Text role metrics of DESIGN.txt 5.2 at unit scale.
    const TextStyle body = regular.text_style(TextRole::Body);
    CHECK_EQ(body.role(), TextRole::Body);
    CHECK_EQ(body.metrics().size, 14.0F);
    CHECK_EQ(body.metrics().weight, 400);
    CHECK_EQ(body.metrics().line_height, 20.0F);
    const TextStyle heading = regular.text_style(TextRole::Heading);
    CHECK_EQ(heading.metrics().size, 21.0F);
    CHECK_EQ(heading.metrics().weight, 600);
    CHECK_EQ(heading.metrics().line_height, 28.0F);
    const TextStyle caption = regular.text_style(TextRole::Caption);
    CHECK_EQ(caption.metrics().size, 12.0F);
    CHECK_EQ(caption.metrics().line_height, 17.0F);

    // Text scale applies to sizes and line heights together.
    const AppearanceSnapshot doubled = AppearanceSnapshot::resolve(
        [] {
            AppearancePreferences p;
            p.text_scale = 2.0F;
            return p;
        }(),
        4);
    CHECK_EQ(doubled.text_style(TextRole::Body).metrics().size, 28.0F);
    CHECK_EQ(doubled.text_style(TextRole::Body).metrics().line_height,
              40.0F);
}

void preference_validation_and_fallbacks() {
    AppearancePreferences invalid;
    invalid.text_scale = -1.0F; // nonpositive: invalid
    CHECK(!invalid.is_valid());
    const AppearanceSnapshot fallback = AppearanceSnapshot::resolve(
        invalid, 1);
    CHECK(!fallback.is_dark());
    CHECK_EQ(fallback.text_scale(), 1.0F);

    AppearancePreferences nan_strength;
    nan_strength.optical_strength = std::nan("");
    CHECK(!nan_strength.is_valid());
    CHECK_EQ(AppearanceSnapshot::resolve(nan_strength, 2).optical_strength(),
             0.55F);

    // A custom accent with zero alpha is invalid and falls back to the
    // default accent.
    AppearancePreferences zero_accent;
    zero_accent.accent = Color::from_linear(0.0F, 0.0F, 0.0F, 0.0F);
    CHECK(!zero_accent.is_valid());
    const AppearanceSnapshot fallback_accent =
        AppearanceSnapshot::resolve(zero_accent, 3);
    const AppearanceSnapshot regular =
        AppearanceSnapshot::resolve(AppearancePreferences{}, 4);
    CHECK(fallback_accent.colors().accent == regular.colors().accent);
}

void custom_accent_pair_resolution() {
    // A dark custom accent keeps white as the on-accent foreground and
    // passes the text contrast target.
    AppearancePreferences dark_accent;
    dark_accent.accent = Color::from_srgb8(0x10, 0x20, 0x60, 255);
    const AppearanceSnapshot snap =
        AppearanceSnapshot::resolve(dark_accent, 5);
    CHECK(role_ratio(snap.colors().text_on_accent, snap.colors().accent) >=
          4.5);

    // A bright mid-gray accent cannot pass 4.5:1 with either intended
    // foreground: the fill itself moves toward the luminance extreme
    // until the pair passes.
    AppearancePreferences mid_gray;
    mid_gray.accent = Color::from_srgb8(0x9E, 0x9E, 0x9E, 255);
    const AppearanceSnapshot adjusted =
        AppearanceSnapshot::resolve(mid_gray, 6);
    CHECK(role_ratio(adjusted.colors().text_on_accent,
                     adjusted.colors().accent) >= 4.4999);
    CHECK(!(adjusted.colors().accent == mid_gray.accent.value()));

    // Interaction tones are derived once, centrally.
    CHECK(adjusted.colors().accent_hover != adjusted.colors().accent);
    CHECK(adjusted.colors().accent_pressed != adjusted.colors().accent);
}

void material_recipes_baseline() {
    const AppearanceSnapshot light = AppearanceSnapshot::resolve(
        AppearancePreferences{}, 1);
    const AppearanceSnapshot dark = AppearanceSnapshot::resolve(
        [] {
            AppearancePreferences p;
            p.color_appearance = ColorAppearance::Dark;
            return p;
        }(),
        2);

    // FrostQuiet: sigma 5, tint weight 0.68 light / 0.76 dark.
    const Material frost_light = light.frost_quiet();
    CHECK(frost_light.is_frost());
    CHECK_EQ(frost_light.frost().blur_sigma, 5.0F);
    CHECK_NEAR(frost_light.frost().tint_weight, 0.68, 1e-6);
    const Material frost_dark = dark.frost_quiet();
    CHECK_NEAR(frost_dark.frost().tint_weight, 0.76, 1e-6);

    // FrostPanel: sigma 9, tint 0.76 light / 0.83 dark, with the floating
    // panel shadow (DESIGN.txt 7.3).
    const Material panel_light = light.frost_panel();
    CHECK_EQ(panel_light.frost().blur_sigma, 9.0F);
    CHECK_NEAR(panel_light.frost().tint_weight, 0.76, 1e-6);
    CHECK_EQ(panel_light.frost().shadow.offset_y, 5.0F);
    CHECK_EQ(panel_light.frost().shadow.sigma, 10.0F);
    CHECK_NEAR(panel_light.frost().shadow.max_alpha, 0.18, 1e-6);
    const Material panel_dark = dark.frost_panel();
    CHECK_NEAR(panel_dark.frost().tint_weight, 0.83, 1e-6);
    CHECK_NEAR(panel_dark.frost().shadow.max_alpha, 0.34, 1e-6);

    // GlassFunctional: sigma 8, tint 0.48/0.60, edge 4, offset 2.0,
    // highlight 0.18/0.22, darkening 0.10/0.16.
    const Material glass_light = light.glass_functional();
    CHECK(glass_light.is_glass());
    CHECK_EQ(glass_light.glass().frost.blur_sigma, 8.0F);
    CHECK_NEAR(glass_light.glass().frost.tint_weight, 0.48, 1e-6);
    CHECK_EQ(glass_light.glass().edge_width, 4.0F);
    CHECK_NEAR(glass_light.glass().max_offset, 2.0F, 1e-6);
    CHECK_NEAR(glass_light.glass().highlight, 0.18F, 1e-6);
    CHECK_NEAR(glass_light.glass().edge_darkening, 0.10F, 1e-6);
    CHECK_EQ(glass_light.glass().dispersion, 0.0F);
    const Material glass_dark = dark.glass_functional();
    CHECK_NEAR(glass_dark.glass().frost.tint_weight, 0.60, 1e-6);
    CHECK_NEAR(glass_dark.glass().highlight, 0.22F, 1e-6);
    CHECK_NEAR(glass_dark.glass().edge_darkening, 0.16F, 1e-6);

    // GlassInteractive: sigma 5, tint 0.27/0.36, edge 3, offset 1.6.
    const Material interactive_light = light.glass_interactive();
    CHECK(interactive_light.is_glass());
    CHECK_EQ(interactive_light.glass().frost.blur_sigma, 5.0F);
    CHECK_NEAR(interactive_light.glass().frost.tint_weight, 0.27, 1e-6);
    CHECK_EQ(interactive_light.glass().edge_width, 3.0F);
    CHECK_NEAR(interactive_light.glass().max_offset, 1.6F, 1e-6);

    // Role map: content is solid, navigation is FrostQuiet, a floating
    // panel is FrostPanel, raised content carries its quiet shadow.
    const Material content = light.material_for(SurfaceRole::Content);
    CHECK(content.is_solid());
    CHECK(content.solid().color == light.colors().surface);
    const Material raised = light.material_for(SurfaceRole::RaisedContent);
    CHECK(raised.is_solid());
    CHECK_NEAR(raised.solid().shadow.max_alpha, 0.12F, 1e-6);
    CHECK_EQ(raised.solid().shadow.sigma, 3.0F);
    CHECK(light.material_for(SurfaceRole::Navigation).is_frost());
    CHECK(light.material_for(SurfaceRole::FloatingPanel).is_frost());
    CHECK(light.material_for(SurfaceRole::InteractiveHighlight).is_glass());
    CHECK(light.material_for(SurfaceRole::Control).is_solid());
}

void optical_strength_response() {
    // Below the default 0.55 the glass tint weight falls by up to 0.18;
    // above it rises toward the 0.94 ceiling; displacement falls toward
    // zero at strength one (DESIGN.txt 7.3).
    const auto resolve = [](float strength) {
        AppearancePreferences p;
        p.optical_strength = strength;
        return AppearanceSnapshot::resolve(p, 1);
    };
    const Material baseline = resolve(0.55F).glass_functional();
    const Material clear = resolve(0.0F).glass_functional();
    const Material tinted = resolve(1.0F).glass_functional();
    CHECK(clear.glass().frost.tint_weight <
          baseline.glass().frost.tint_weight);
    CHECK_NEAR(clear.glass().frost.tint_weight,
               0.48F - 0.18F, 1e-6);
    CHECK_NEAR(tinted.glass().frost.tint_weight, 0.94F, 1e-6);
    CHECK_NEAR(tinted.glass().max_offset, 0.0F, 1e-6);
    CHECK_EQ(baseline.glass().max_offset, 2.0F);
    // Frost narrows the clear end by at most 0.08 and does not rise above
    // its baseline above the default.
    const Material frost_baseline = resolve(0.55F).frost_panel();
    const Material frost_clear = resolve(0.0F).frost_panel();
    const Material frost_full = resolve(1.0F).frost_panel();
    CHECK_NEAR(frost_clear.frost().tint_weight, 0.76F - 0.08F, 1e-6);
    CHECK_NEAR(frost_full.frost().tint_weight, 0.76F, 1e-6);
    CHECK_NEAR(frost_baseline.frost().tint_weight, 0.76F, 1e-6);
}

void accessibility_recipe_enforcement() {
    const auto resolve = [](ColorAppearance appearance,
                            TransparencyPreference transparency,
                            ContrastPreference contrast) {
        AppearancePreferences p;
        p.color_appearance = appearance;
        p.transparency = transparency;
        p.contrast = contrast;
        return AppearanceSnapshot::resolve(p, 1);
    };

    // Reduced transparency: every functional role resolves a legible
    // solid (DESIGN.txt 7.3), regardless of the optical strength.
    for (const float strength : {0.0F, 0.55F, 1.0F}) {
        AppearancePreferences p;
        p.color_appearance = ColorAppearance::Light;
        p.transparency = TransparencyPreference::Reduced;
        p.optical_strength = strength;
        const AppearanceSnapshot snap = AppearanceSnapshot::resolve(p, 1);
        CHECK(snap.frost_quiet().is_solid());
        CHECK(snap.frost_panel().is_solid());
        CHECK(snap.glass_functional().is_solid());
        CHECK(snap.glass_interactive().is_solid());
        CHECK(snap.material_for(SurfaceRole::Navigation).is_solid());
    }

    // Increased contrast: frost resolves a protective tint weight (>=
    // 0.85) and glass resolves the protective frost/solid form.
    const AppearanceSnapshot contrasted = resolve(
        ColorAppearance::Light, TransparencyPreference::Standard,
        ContrastPreference::Increased);
    CHECK(contrasted.frost_quiet().is_frost());
    CHECK(contrasted.frost_quiet().frost().tint_weight >= 0.85F);
    CHECK(!contrasted.glass_functional().is_glass());
    CHECK(contrasted.glass_interactive().is_solid());

    // The preference echoes stay queryable on the snapshot.
    CHECK(contrasted.contrast() == ContrastPreference::Increased);
    CHECK(contrasted.transparency() ==
          TransparencyPreference::Standard);
}

void snapshots_are_stable_and_comparable() {
    const AppearanceSnapshot a = AppearanceSnapshot::resolve(
        AppearancePreferences{}, 7);
    const AppearanceSnapshot b = AppearanceSnapshot::resolve(
        AppearancePreferences{}, 8);
    CHECK(a != b); // different generations
    CHECK(a.generation() == 7);
    CHECK(b.generation() == 8);
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    palette_token_values();
    documented_contrast_targets();
    density_and_tokens();
    preference_validation_and_fallbacks();
    custom_accent_pair_resolution();
    material_recipes_baseline();
    optical_strength_response();
    accessibility_recipe_enforcement();
    snapshots_are_stable_and_comparable();
    return ::fluido::test::summary("appearance_tests");
}
