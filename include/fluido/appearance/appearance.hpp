// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>

#include <fluido/animation/animation.hpp>
#include <fluido/foundation/color.hpp>
#include <fluido/graphics/material.hpp>
#include <fluido/text/text_style.hpp>

#include <fluido/appearance/preferences.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Semantic functional surface roles of DESIGN.txt 7.2. The appearance
// resolver maps a role and the effective preferences onto one material
// recipe.
enum class SurfaceRole {
    Content,
    RaisedContent,
    Navigation,
    FloatingPanel,
    Overlay,
    Control,
    InteractiveHighlight,
};

// The resolved palette (DESIGN.txt 4.3). Colors are linear premultiplied
// values; opaque role pairs carry the documented contrast targets
// (DESIGN.txt 4.4) asserted by the appearance tests.
struct ColorRoles {
    Color canvas{};
    Color surface{};
    Color raised_content{};
    Color field{};
    Color text_primary{};
    Color text_secondary{};
    Color text_muted{};
    Color border_interactive{};
    Color separator_decorative{};
    Color accent{};
    Color accent_hover{};
    Color accent_pressed{};
    Color text_on_accent{};
    Color selection{};
    Color text_on_selection{};
    Color destructive{};
    Color success{};
    Color warning{};
    Color focus{};
    Color disabled_text{};
    Color disabled_fill{};
    Color control_hover{};
    Color control_pressed{};
    Color track{};
    Color knob{};
};

// Density-dependent minimum metrics of DESIGN.txt 6.3 (logical units,
// regular text scale).
struct DensityMetrics {
    float control_height = 32.0F;
    float control_padding_inline = 11.0F;
    float control_padding_block = 6.0F;
    float control_icon_size = 16.0F;
    float control_icon_gap = 8.0F;
    float icon_only_target_minimum = 32.0F;
    float menu_item_height_minimum = 30.0F;
    float sidebar_row_height_minimum = 32.0F;
    float field_height_minimum = 32.0F;
    float form_row_height_minimum = 36.0F;
    float group_gap = 12.0F;
    float panel_content_inset = 16.0F;
    float toolbar_band_minimum = 44.0F;
    float scroll_thumb_visible_width = 6.0F;
    float scroll_thumb_hit_width = 14.0F;

    friend constexpr bool operator==(const DensityMetrics& a,
                                     const DensityMetrics& b) noexcept {
        return a.control_height == b.control_height &&
               a.control_padding_inline == b.control_padding_inline &&
               a.control_padding_block == b.control_padding_block &&
               a.control_icon_size == b.control_icon_size &&
               a.control_icon_gap == b.control_icon_gap &&
               a.icon_only_target_minimum == b.icon_only_target_minimum &&
               a.menu_item_height_minimum == b.menu_item_height_minimum &&
               a.sidebar_row_height_minimum == b.sidebar_row_height_minimum &&
               a.field_height_minimum == b.field_height_minimum &&
               a.form_row_height_minimum == b.form_row_height_minimum &&
               a.group_gap == b.group_gap &&
               a.panel_content_inset == b.panel_content_inset &&
               a.toolbar_band_minimum == b.toolbar_band_minimum &&
               a.scroll_thumb_visible_width ==
                   b.scroll_thumb_visible_width &&
               a.scroll_thumb_hit_width == b.scroll_thumb_hit_width;
    }
    friend constexpr bool operator!=(const DensityMetrics& a,
                                     const DensityMetrics& b) noexcept {
        return !(a == b);
    }
};

// Corner radii of the shape family (DESIGN.txt 6.4, logical units).
struct ShapeRadii {
    float small_indicator = 4.0F;
    float control = 7.0F;
    float field = 7.0F;
    float control_group = 9.0F;
    float selection = 8.0F;
    float raised_content = 10.0F;
    float popup_menu = 12.0F;
    float floating_panel = 16.0F;
    float client_decoration = 12.0F;
    // Capsule: min(width, height) / 2 by construction, not a fixed token.
};

// The one spacing token family of DESIGN.txt 6.2 (logical units).
struct SpacingTokens {
    float none = 0.0F;
    float hair = 2.0F;
    float tight = 4.0F;
    float small = 6.0F;
    float adjacent = 8.0F;
    float group = 12.0F;
    float inset = 16.0F;
    float section = 20.0F;
    float major = 24.0F;
    float generous = 32.0F;
};

// The immutable resolved appearance of one generation: one canonical token
// table, the preference echo and the material recipe resolution. Views and
// controls consume the resolved values; the renderer receives only the
// numeric material descriptions. A snapshot is created by resolve() and
// never mutated afterwards.
class AppearanceSnapshot {
public:
    // Resolves the effective preferences into a new immutable generation.
    // An invalid preference set resolves with the documented deterministic
    // fallbacks (light appearance, default accent, regular density, unit
    // text scale, default optical strength) rather than failing: the
    // preference system is the host's, the resolved table is Fluido's.
    FLUIDO_API static AppearanceSnapshot resolve(
        const AppearancePreferences& preferences,
        std::uint64_t generation) noexcept;

    std::uint64_t generation() const noexcept { return generation_; }

    bool is_dark() const noexcept { return dark_; }
    const ColorRoles& colors() const noexcept { return colors_; }
    const DensityMetrics& density() const noexcept { return density_; }
    const ShapeRadii& radii() const noexcept { return radii_; }
    const SpacingTokens& spacing() const noexcept { return spacing_; }

    // Resolved text style of one role under the effective text scale.
    FLUIDO_API TextStyle text_style(TextRole role) const noexcept;

    // Preference echoes consumed by later phases (borders, motion,
    // direction, activity, text scale).
    BorderPreference borders() const noexcept { return borders_; }
    MotionPreference motion() const noexcept { return motion_; }
    LayoutDirection direction() const noexcept { return direction_; }
    ActivityState activity() const noexcept { return activity_; }
    ContrastPreference contrast() const noexcept { return contrast_; }
    TransparencyPreference transparency() const noexcept {
        return transparency_;
    }
    float text_scale() const noexcept { return text_scale_; }
    float optical_strength() const noexcept { return optical_strength_; }

    // The recipe of one functional surface role under the effective
    // preferences (DESIGN.txt 7.2/7.3): reduced transparency resolves a
    // legible solid regardless of optical strength; increased contrast
    // resolves a protective tint or solid; the optical strength applies the
    // documented tint/displacement response.
    FLUIDO_API Material material_for(SurfaceRole role) const noexcept;

    // The named commissioning recipes of DESIGN.txt 7.3 under this
    // snapshot's preferences; material_for() builds on these.
    FLUIDO_API Material frost_quiet() const noexcept;
    FLUIDO_API Material frost_panel() const noexcept;
    FLUIDO_API Material glass_functional() const noexcept;
    FLUIDO_API Material glass_interactive() const noexcept;

    friend bool operator==(const AppearanceSnapshot& a,
                           const AppearanceSnapshot& b) noexcept;
    friend bool operator!=(const AppearanceSnapshot& a,
                           const AppearanceSnapshot& b) noexcept {
        return !(a == b);
    }

private:
    AppearanceSnapshot() = default;

    std::uint64_t generation_ = 1;
    bool dark_ = false;
    ColorRoles colors_{};
    DensityMetrics density_{};
    ShapeRadii radii_{};
    SpacingTokens spacing_{};
    float text_scale_ = 1.0F;
    float optical_strength_ = 0.55F;
    BorderPreference borders_ = BorderPreference::Standard;
    MotionPreference motion_ = MotionPreference::Standard;
    LayoutDirection direction_ = LayoutDirection::Ltr;
    ActivityState activity_ = ActivityState::Active;
    ContrastPreference contrast_ = ContrastPreference::Standard;
    TransparencyPreference transparency_ = TransparencyPreference::Standard;
};

// Equality of resolved snapshots is part of the exported surface: the
// deterministic resolution checks of the tests compare generations.
FLUIDO_API bool operator==(const AppearanceSnapshot& a,
                           const AppearanceSnapshot& b) noexcept;

} // namespace fluido
