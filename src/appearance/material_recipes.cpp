// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Material recipe resolution of DESIGN.txt 7.2/7.3 under the effective
// preferences. The appearance domain owns the numeric recipes; the
// graphics engine consumes the resolved numeric descriptions only.

#include <algorithm>
#include <cmath>

#include "tokens.hpp"

#include <fluido/appearance/appearance.hpp>

namespace fluido {

namespace {

// The commissioning baseline of DESIGN.txt 7.3: tint weight is the
// linear-light mix of the diffused optical background and the tint color;
// light/dark variants per appearance.
struct RecipeBaseline {
    float blur_sigma;
    float tint_weight_light;
    float tint_weight_dark;
    float edge_width;
    float max_offset;
};

constexpr RecipeBaseline kFrostQuiet{5.0F, 0.68F, 0.76F, 0.0F, 0.0F};
constexpr RecipeBaseline kFrostPanel{9.0F, 0.76F, 0.83F, 0.0F, 0.0F};
constexpr RecipeBaseline kGlassFunctional{8.0F, 0.48F, 0.60F, 4.0F, 2.0F};
constexpr RecipeBaseline kGlassInteractive{5.0F, 0.27F, 0.36F, 3.0F, 1.6F};

constexpr float kDefaultStrength = 0.55F;
constexpr float kTintFloor = 0.12F;
constexpr float kTintCeiling = 0.94F;
// Increased contrast resolves a protective tint weight (DESIGN.txt 7.3).
constexpr float kProtectiveTint = 0.85F;

// Optical appearance strength response of DESIGN.txt 7.3: below the
// default the tint weight falls (bounded), above it the weight rises
// toward the ceiling. Frost only narrows the clear end by at most 0.08
// because its purpose is diffusion and protection.
float tint_weight_response(const RecipeBaseline& baseline, bool dark,
                           bool frost_recipe, float strength) noexcept {
    const float a0 = dark ? baseline.tint_weight_dark
                          : baseline.tint_weight_light;
    const float p = std::clamp(strength, 0.0F, 1.0F);
    if (frost_recipe) {
        if (p < kDefaultStrength) {
            return std::max(a0 - 0.08F * (kDefaultStrength - p) /
                                 kDefaultStrength,
                            a0 - 0.08F);
        }
        return a0;
    }
    float weight;
    if (p <= kDefaultStrength) {
        weight = a0 - 0.18F * (kDefaultStrength - p) / kDefaultStrength;
    } else {
        weight = a0 + (kTintCeiling - a0) * (p - kDefaultStrength) /
                           (1.0F - kDefaultStrength);
    }
    return std::clamp(weight, kTintFloor, kTintCeiling);
}

// Beyond the default strength, displacement falls toward zero at p = 1
// and the highlight with it (DESIGN.txt 7.3: more opacity does not need
// more optics).
float optics_scale(float strength) noexcept {
    const float p = std::clamp(strength, 0.0F, 1.0F);
    if (p <= kDefaultStrength) {
        return 1.0F;
    }
    return 1.0F - (p - kDefaultStrength) / (1.0F - kDefaultStrength);
}

ShadowSpec panel_shadow(bool dark) noexcept {
    return ShadowSpec{5.0F, 10.0F, dark ? 0.34F : 0.18F};
}

ShadowSpec raised_shadow(bool dark) noexcept {
    return ShadowSpec{1.0F, 3.0F, dark ? 0.22F : 0.12F};
}

struct Recipe {
    FrostMaterial frost;
    float edge_width;
    float max_offset;
};

// Assembles one recipe's frost base with the tint weight response; a
// reduced-transparency or increased-contrast context resolves a legible
// solid or a protective frost instead (DESIGN.txt 7.3's fallback rules).
FrostMaterial frost_base(const RecipeBaseline& baseline,
                         const AppearanceSnapshot& snapshot,
                         const Color& tint_color) noexcept {
    FrostMaterial frost;
    frost.blur_sigma = baseline.blur_sigma;
    frost.tint_color = tint_color;
    frost.tint_weight = tint_weight_response(
        baseline, snapshot.is_dark(), baseline.edge_width == 0.0F,
        snapshot.optical_strength());
    frost.opacity = 1.0F;
    return frost;
}

Material solid_from(const Color& color) noexcept {
    return Material::solid(SolidMaterial{color});
}

} // namespace

Material AppearanceSnapshot::frost_quiet() const noexcept {
    if (transparency_ == TransparencyPreference::Reduced) {
        return solid_from(colors_.surface);
    }
    FrostMaterial frost = frost_base(kFrostQuiet, *this, colors_.surface);
    if (contrast_ == ContrastPreference::Increased) {
        frost.tint_weight = std::max(frost.tint_weight, kProtectiveTint);
    }
    return Material::frost(frost);
}

Material AppearanceSnapshot::frost_panel() const noexcept {
    if (transparency_ == TransparencyPreference::Reduced) {
        return solid_from(colors_.raised_content);
    }
    FrostMaterial frost =
        frost_base(kFrostPanel, *this, colors_.raised_content);
    frost.shadow = panel_shadow(dark_);
    if (contrast_ == ContrastPreference::Increased) {
        frost.tint_weight = std::max(frost.tint_weight, kProtectiveTint);
    }
    return Material::frost(frost);
}

Material AppearanceSnapshot::glass_functional() const noexcept {
    if (transparency_ == TransparencyPreference::Reduced) {
        return solid_from(colors_.raised_content);
    }
    if (contrast_ == ContrastPreference::Increased) {
        // A protective frost in the same shape keeps the surface legible
        // (DESIGN.txt 4.2/7.3: sufficient protective tint or solid).
        FrostMaterial frost =
            frost_base(kFrostPanel, *this, colors_.raised_content);
        frost.tint_weight = std::max(frost.tint_weight, kProtectiveTint);
        frost.shadow = panel_shadow(dark_);
        return Material::frost(frost);
    }
    const float scale = optics_scale(optical_strength_);
    GlassMaterial glass;
    glass.frost =
        frost_base(kGlassFunctional, *this, colors_.raised_content);
    glass.frost.shadow = panel_shadow(dark_);
    glass.edge_width = kGlassFunctional.edge_width;
    glass.max_offset = kGlassFunctional.max_offset * scale;
    // Dispersion is off by default in dense and general surfaces
    // (DESIGN.txt 7.3); the fixture demonstrates it explicitly.
    glass.dispersion = 0.0F;
    glass.highlight = (dark_ ? 0.22F : 0.18F) * scale;
    glass.edge_darkening = dark_ ? 0.16F : 0.10F;
    return Material::glass(glass);
}

Material AppearanceSnapshot::glass_interactive() const noexcept {
    if (transparency_ == TransparencyPreference::Reduced) {
        return solid_from(colors_.control_hover);
    }
    if (contrast_ == ContrastPreference::Increased) {
        return solid_from(colors_.control_hover);
    }
    const float scale = optics_scale(optical_strength_);
    GlassMaterial glass;
    glass.frost = frost_base(kGlassInteractive, *this, colors_.surface);
    glass.edge_width = kGlassInteractive.edge_width;
    glass.max_offset = kGlassInteractive.max_offset * scale;
    glass.dispersion = 0.0F;
    glass.highlight = (dark_ ? 0.22F : 0.18F) * scale;
    glass.edge_darkening = dark_ ? 0.16F : 0.10F;
    return Material::glass(glass);
}

Material AppearanceSnapshot::material_for(SurfaceRole role) const noexcept {
    switch (role) {
    case SurfaceRole::Content:
        return Material::solid(SolidMaterial{colors_.surface});
    case SurfaceRole::RaisedContent:
        return Material::solid(
            SolidMaterial{colors_.raised_content, raised_shadow(dark_)});
    case SurfaceRole::Navigation:
        return frost_quiet();
    case SurfaceRole::FloatingPanel:
        return frost_panel();
    case SurfaceRole::Overlay:
        return frost_panel();
    case SurfaceRole::Control:
        return Material::solid(SolidMaterial{colors_.surface});
    case SurfaceRole::InteractiveHighlight:
        return glass_interactive();
    }
    return Material::solid(SolidMaterial{colors_.surface});
}

} // namespace fluido
