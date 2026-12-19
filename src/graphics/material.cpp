// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <cmath>

#include <fluido/graphics/material.hpp>

namespace fluido {

namespace {

bool finite_color(const Color& color) noexcept {
    const auto finite = [](float c) noexcept {
        return c == c && c <= std::numeric_limits<float>::max() &&
               c >= -std::numeric_limits<float>::max();
    };
    return finite(color.red()) && finite(color.green()) &&
           finite(color.blue()) && finite(color.alpha());
}

bool valid_shadow(const ShadowSpec& shadow) noexcept {
    return std::isfinite(shadow.offset_y) && std::isfinite(shadow.sigma) &&
           std::isfinite(shadow.max_alpha) && shadow.offset_y >= 0.0F &&
           shadow.sigma >= 0.0F && shadow.max_alpha >= 0.0F &&
           shadow.max_alpha <= 1.0F;
}

bool valid_frost(const FrostMaterial& frost) noexcept {
    return std::isfinite(frost.blur_sigma) && frost.blur_sigma >= 0.0F &&
           frost.blur_sigma <= 4096.0F && finite_color(frost.tint_color) &&
           std::isfinite(frost.tint_weight) &&
           frost.tint_weight >= 0.0F && frost.tint_weight <= 1.0F &&
           std::isfinite(frost.opacity) && frost.opacity >= 0.0F &&
           frost.opacity <= 1.0F && valid_shadow(frost.shadow);
}

// Conservative blur support multiple of the Gaussian standard deviation
// (DESIGN.txt 7.3's planning model: 3 sigma plus transform and AA
// extents; the implemented filter's own reach is validated by the
// material fixture).
constexpr float kBlurSupportSigma = 3.0F;

float shadow_reach(const ShadowSpec& shadow) noexcept {
    if (shadow.max_alpha <= 0.0F) {
        return 0.0F;
    }
    return kBlurSupportSigma * shadow.sigma + std::fabs(shadow.offset_y);
}

} // namespace

bool Material::is_valid() const noexcept {
    if (is_solid_) {
        return finite_color(solid_.color) && valid_shadow(solid_.shadow);
    }
    if (is_frost_ || is_glass_) {
        if (!valid_frost(frost_)) {
            return false;
        }
        if (!is_glass_) {
            return true;
        }
        const Optics& optics = optics_;
        const auto finite = [](float value) noexcept {
            return std::isfinite(value);
        };
        return finite(optics.edge_width) && optics.edge_width >= 0.0F &&
               finite(optics.max_offset) && optics.max_offset >= 0.0F &&
               optics.max_offset <= 64.0F &&
               finite(optics.dispersion) && optics.dispersion >= 0.0F &&
               optics.dispersion <= 1.0F && finite(optics.highlight) &&
               optics.highlight >= 0.0F && optics.highlight <= 1.0F &&
               finite(optics.edge_darkening) &&
               optics.edge_darkening >= 0.0F &&
               optics.edge_darkening <= 1.0F;
    }
    return false;
}

float Material::effect_reach() const noexcept {
    if (!is_valid()) {
        return 0.0F;
    }
    if (is_solid_) {
        return shadow_reach(solid_.shadow);
    }
    float reach = kBlurSupportSigma * frost_.blur_sigma;
    reach = std::max(reach, shadow_reach(frost_.shadow));
    if (is_glass_) {
        // The optical band and the bounded displacement both widen the
        // region the material reads from.
        reach = std::max(reach, optics_.edge_width + optics_.max_offset);
    }
    return reach;
}

bool operator==(const Material& a, const Material& b) noexcept {
    if (a.is_solid_ != b.is_solid_ || a.is_frost_ != b.is_frost_ ||
        a.is_glass_ != b.is_glass_) {
        return false;
    }
    if (a.is_solid_) {
        return a.solid_ == b.solid_;
    }
    if (a.frost_ != b.frost_) {
        return false;
    }
    if (!a.is_glass_) {
        return true;
    }
    return a.optics_.edge_width == b.optics_.edge_width &&
           a.optics_.max_offset == b.optics_.max_offset &&
           a.optics_.dispersion == b.optics_.dispersion &&
           a.optics_.highlight == b.optics_.highlight &&
           a.optics_.edge_darkening == b.optics_.edge_darkening;
}

} // namespace fluido
