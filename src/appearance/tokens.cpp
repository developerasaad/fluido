// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <array>
#include <cstdint>

#include "tokens.hpp"

namespace fluido::appearance {

namespace {

// One authored palette entry: the light/dark sRGB bytes of DESIGN.txt
// 4.3. Alpha is opaque for every role.
struct RoleBytes {
    std::uint8_t light[4];
    std::uint8_t dark[4];
};

// The palette table, ordered to fill ColorRoles member by member.
constexpr RoleBytes kPalette[] = {
    {{0xF3, 0xF5, 0xF8, 0xFF}, {0x16, 0x1B, 0x24, 0xFF}}, // canvas
    {{0xFF, 0xFF, 0xFF, 0xFF}, {0x1D, 0x24, 0x30, 0xFF}}, // surface
    {{0xE8, 0xEC, 0xF2, 0xFF}, {0x28, 0x31, 0x40, 0xFF}}, // raised content
    {{0xFF, 0xFF, 0xFF, 0xFF}, {0x20, 0x28, 0x36, 0xFF}}, // field
    {{0x20, 0x26, 0x34, 0xFF}, {0xF1, 0xF4, 0xFA, 0xFF}}, // text primary
    {{0x49, 0x56, 0x6A, 0xFF}, {0xBF, 0xCA, 0xDE, 0xFF}}, // text secondary
    {{0x5D, 0x68, 0x7A, 0xFF}, {0xA2, 0xAF, 0xC3, 0xFF}}, // text muted
    {{0x71, 0x7E, 0x91, 0xFF}, {0x85, 0x93, 0xA9, 0xFF}}, // border interactive
    {{0xCF, 0xD6, 0xE1, 0xFF}, {0x3F, 0x4B, 0x60, 0xFF}}, // separator
    {{0x3F, 0x51, 0xB5, 0xFF}, {0xA5, 0xB1, 0xFF, 0xFF}}, // accent
    {{0xFF, 0xFF, 0xFF, 0xFF}, {0x19, 0x23, 0x4F, 0xFF}}, // on-accent
    {{0xDC, 0xE3, 0xFF, 0xFF}, {0x35, 0x48, 0x7C, 0xFF}}, // selection
    {{0x28, 0x37, 0x78, 0xFF}, {0xEE, 0xF1, 0xFF, 0xFF}}, // on-selection
    {{0xA7, 0x2C, 0x3F, 0xFF}, {0xFF, 0x9D, 0xA9, 0xFF}}, // destructive
    {{0x21, 0x6C, 0x51, 0xFF}, {0x82, 0xD9, 0xB5, 0xFF}}, // success
    {{0x85, 0x56, 0x16, 0xFF}, {0xF0, 0xC1, 0x7B, 0xFF}}, // warning
    {{0x3C, 0x4E, 0xBA, 0xFF}, {0xA5, 0xB1, 0xFF, 0xFF}}, // focus
    {{0x5A, 0x66, 0x78, 0xFF}, {0xA8, 0xB5, 0xC9, 0xFF}}, // disabled text
    {{0xE4, 0xE8, 0xEE, 0xFF}, {0x30, 0x39, 0x49, 0xFF}}, // disabled fill
    {{0xE5, 0xEA, 0xF1, 0xFF}, {0x32, 0x3D, 0x4E, 0xFF}}, // control hover
    {{0xD5, 0xDD, 0xE8, 0xFF}, {0x41, 0x4E, 0x63, 0xFF}}, // control pressed
    {{0x71, 0x7E, 0x91, 0xFF}, {0x74, 0x83, 0x9A, 0xFF}}, // track
    {{0xFF, 0xFF, 0xFF, 0xFF}, {0xEA, 0xF0, 0xF8, 0xFF}}, // knob
};

ColorRoles make_palette(bool dark) noexcept {
    ColorRoles roles;
    const RoleBytes* bytes = kPalette;
    const auto next = [&bytes, dark]() noexcept {
        const RoleBytes& entry = *bytes++;
        return dark ? Color::from_srgb8(entry.dark[0], entry.dark[1],
                                        entry.dark[2], entry.dark[3])
                    : Color::from_srgb8(entry.light[0], entry.light[1],
                                        entry.light[2], entry.light[3]);
    };
    roles.canvas = next();
    roles.surface = next();
    roles.raised_content = next();
    roles.field = next();
    roles.text_primary = next();
    roles.text_secondary = next();
    roles.text_muted = next();
    roles.border_interactive = next();
    roles.separator_decorative = next();
    roles.accent = next();
    roles.text_on_accent = next();
    roles.selection = next();
    roles.text_on_selection = next();
    roles.destructive = next();
    roles.success = next();
    roles.warning = next();
    roles.focus = next();
    roles.disabled_text = next();
    roles.disabled_fill = next();
    roles.control_hover = next();
    roles.control_pressed = next();
    roles.track = next();
    roles.knob = next();
    return roles;
}

} // namespace

const ColorRoles& palette(bool dark) noexcept {
    static const ColorRoles light = make_palette(false);
    static const ColorRoles dark_palette = make_palette(true);
    return dark ? dark_palette : light;
}

DensityMetrics density_metrics(Density density) noexcept {
    switch (density) {
    case Density::Compact:
        return DensityMetrics{28.0F, 9.0F, 4.0F, 14.0F, 6.0F, 28.0F,
                               26.0F, 28.0F, 28.0F, 32.0F, 8.0F, 12.0F,
                               40.0F, 5.0F, 12.0F};
    case Density::Comfortable:
        return DensityMetrics{38.0F, 14.0F, 8.0F, 20.0F, 8.0F, 38.0F,
                               36.0F, 38.0F, 38.0F, 42.0F, 16.0F, 20.0F,
                               50.0F, 8.0F, 18.0F};
    case Density::Regular:
        break;
    }
    return DensityMetrics{};
}

const ShapeRadii& shape_radii() noexcept {
    static const ShapeRadii radii;
    return radii;
}

const SpacingTokens& spacing_tokens() noexcept {
    static const SpacingTokens tokens;
    return tokens;
}

Color mix_linear(const Color& from, const Color& to, float weight) noexcept {
    if (!(weight > 0.0F)) {
        return from;
    }
    if (!(weight < 1.0F)) {
        return to;
    }
    return Color::from_linear_premultiplied(
        from.red() + (to.red() - from.red()) * weight,
        from.green() + (to.green() - from.green()) * weight,
        from.blue() + (to.blue() - from.blue()) * weight,
        from.alpha() + (to.alpha() - from.alpha()) * weight);
}

} // namespace fluido::appearance
