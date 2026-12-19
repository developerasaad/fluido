// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <cmath>
#include <cstddef>

#include "tokens.hpp"

#include <fluido/appearance/appearance.hpp>

namespace fluido {

namespace {

using appearance::mix_linear;

// Bounded linear luminance adjustment of a custom accent fill until the
// chosen on-accent foreground passes the 4.5:1 text target of DESIGN.txt
// 4.4. Returns the adjusted pair.
struct AccentPair {
    Color fill;
    Color foreground;
};

bool text_contrast_ok(const Color& fill, const Color& foreground) noexcept {
    return Color::contrast_ratio(foreground, fill) >= 4.5;
}

AccentPair resolve_custom_accent(const Color& accent, bool dark,
                                  const ColorRoles& palette) noexcept {
    const Color white = Color::from_srgb8(255, 255, 255, 255);
    const Color dark_on = palette.text_on_accent;
    // Pick the better of the two intended on-accent foregrounds.
    const double on_white = Color::contrast_ratio(white, accent);
    const double on_dark = Color::contrast_ratio(dark_on, accent);
    Color foreground = on_white >= on_dark ? white : dark_on;
    if (text_contrast_ok(accent, foreground)) {
        return AccentPair{accent, foreground};
    }
    // Neither passes: move the fill toward the luminance extreme of the
    // appearance until it does (bounded steps in linear light).
    const Color target = dark ? white : Color::from_srgb8(0, 0, 0, 255);
    Color fill = accent;
    for (int step = 0; step < 64; ++step) {
        if (text_contrast_ok(fill, foreground)) {
            break;
        }
        fill = mix_linear(fill, target, 1.0F / 16.0F);
        foreground = Color::contrast_ratio(white, fill) >=
                             Color::contrast_ratio(dark_on, fill)
                         ? white
                         : dark_on;
    }
    return AccentPair{fill, foreground};
}

} // namespace

bool AppearancePreferences::is_valid() const noexcept {
    const bool accent_ok = !accent.has_value() ||
                           (accent->red() == accent->red() &&
                            accent->green() == accent->green() &&
                            accent->blue() == accent->blue() &&
                            accent->alpha() == accent->alpha() &&
                            accent->alpha() > 0.0F);
    return accent_ok && std::isfinite(text_scale) && text_scale > 0.0F &&
           std::isfinite(optical_strength) && optical_strength >= 0.0F &&
           optical_strength <= 1.0F;
}

AppearanceSnapshot AppearanceSnapshot::resolve(
    const AppearancePreferences& preferences,
    std::uint64_t generation) noexcept {
    // Deterministic fallbacks for invalid inputs (DESIGN.txt 4.2): light
    // appearance, regular density, unit text scale, default strength.
    // System with no discovered source falls back to light; the Linux
    // preference adapter (later phase) resolves the actual system value
    // before reaching here.
    const bool valid = preferences.is_valid();
    const bool dark =
        preferences.color_appearance == ColorAppearance::Dark;

    AppearanceSnapshot snapshot;
    snapshot.generation_ = generation;
    snapshot.dark_ = dark;
    snapshot.colors_ = appearance::palette(dark);
    snapshot.density_ =
        appearance::density_metrics(valid ? preferences.density
                                          : Density::Regular);
    snapshot.radii_ = appearance::shape_radii();
    snapshot.spacing_ = appearance::spacing_tokens();
    snapshot.text_scale_ =
        valid && preferences.text_scale > 0.0F ? preferences.text_scale : 1.0F;
    snapshot.optical_strength_ =
        valid ? preferences.optical_strength : 0.55F;
    snapshot.borders_ = preferences.borders;
    snapshot.motion_ = preferences.motion;
    snapshot.direction_ = preferences.direction;
    snapshot.activity_ = preferences.activity;
    snapshot.contrast_ = preferences.contrast;
    snapshot.transparency_ = preferences.transparency;

    if (valid && preferences.accent.has_value()) {
        const AccentPair pair =
            resolve_custom_accent(*preferences.accent, dark,
                                   snapshot.colors_);
        snapshot.colors_.accent = pair.fill;
        snapshot.colors_.text_on_accent = pair.foreground;
    }

    // Derived accent interaction tones (DESIGN.txt 4.3's original mix
    // weights in linear light): light darkens toward the dark on-accent
    // color on hover/press; dark lightens toward white on hover and
    // darkens toward its dark on-accent color on press.
    const Color accent = snapshot.colors_.accent;
    if (dark) {
        const Color white = Color::from_srgb8(255, 255, 255, 255);
        snapshot.colors_.accent_hover = mix_linear(
            accent, white, 0.04F);
        snapshot.colors_.accent_pressed = mix_linear(
            accent, snapshot.colors_.text_on_accent, 0.08F);
    } else {
        const Color dark_primary = Color::from_srgb8(0x19, 0x23, 0x4F, 0xFF);
        snapshot.colors_.accent_hover = mix_linear(
            accent, dark_primary, 0.06F);
        snapshot.colors_.accent_pressed = mix_linear(
            accent, dark_primary, 0.12F);
    }
    return snapshot;
}

TextStyle AppearanceSnapshot::text_style(TextRole role) const noexcept {
    const TextStyleMetrics nominal = TextStyle::nominal_metrics(role);
    const float factor = text_scale_ > 0.0F && std::isfinite(text_scale_)
                             ? text_scale_
                             : 1.0F;
    return TextStyle(role, nominal.size * factor, nominal.weight,
                     nominal.line_height * factor);
}

namespace {

bool same_palette(const ColorRoles& a, const ColorRoles& b) noexcept {
    const Color* left = reinterpret_cast<const Color*>(&a);
    const Color* right = reinterpret_cast<const Color*>(&b);
    for (std::size_t i = 0; i < sizeof(ColorRoles) / sizeof(Color); ++i) {
        if (left[i] != right[i]) {
            return false;
        }
    }
    return true;
}

} // namespace

bool operator==(const AppearanceSnapshot& a,
                const AppearanceSnapshot& b) noexcept {
    return a.generation_ == b.generation_ && a.dark_ == b.dark_ &&
           same_palette(a.colors_, b.colors_) &&
           a.density_ == b.density_ && a.text_scale_ == b.text_scale_ &&
           a.optical_strength_ == b.optical_strength_ &&
           a.borders_ == b.borders_ && a.motion_ == b.motion_ &&
           a.direction_ == b.direction_ && a.activity_ == b.activity_ &&
           a.contrast_ == b.contrast_ &&
           a.transparency_ == b.transparency_;
}

} // namespace fluido
