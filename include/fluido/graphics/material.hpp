// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <limits>

#include <fluido/foundation/color.hpp>
#include <fluido/foundation/geometry.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Elevation shadow of a material recipe (DESIGN.txt 7.3): a soft shadow of
// the material shape, offset along y and diffused with an approximate
// Gaussian standard deviation, both in logical units. max_alpha = 0 means
// no shadow.
struct ShadowSpec {
    float offset_y = 0.0F;
    float sigma = 0.0F;
    float max_alpha = 0.0F;

    friend constexpr bool operator==(const ShadowSpec& a,
                                     const ShadowSpec& b) noexcept {
        return a.offset_y == b.offset_y && a.sigma == b.sigma &&
               a.max_alpha == b.max_alpha;
    }
    friend constexpr bool operator!=(const ShadowSpec& a,
                                     const ShadowSpec& b) noexcept {
        return !(a == b);
    }
};

// Opaque color fill with an optional quiet elevation shadow.
struct SolidMaterial {
    Color color{};
    ShadowSpec shadow{};

    friend bool operator==(const SolidMaterial& a,
                           const SolidMaterial& b) noexcept {
        return a.color == b.color && a.shadow == b.shadow;
    }
    friend bool operator!=(const SolidMaterial& a,
                           const SolidMaterial& b) noexcept {
        return !(a == b);
    }
};

// Standard backdrop diffusion with a tint, the recipe family behind quiet
// and panel surfaces. `blur_sigma` is the approximate effective Gaussian
// standard deviation of the interior diffusion in logical units;
// `tint_weight` is the linear-light mix of the diffused optical background
// with `tint_color` (DESIGN.txt 7.3). `opacity` scales the whole material
// coverage.
struct FrostMaterial {
    float blur_sigma = 0.0F;
    Color tint_color{};
    float tint_weight = 0.0F;
    float opacity = 1.0F;
    ShadowSpec shadow{};

    friend bool operator==(const FrostMaterial& a,
                           const FrostMaterial& b) noexcept {
        return a.blur_sigma == b.blur_sigma && a.tint_color == b.tint_color &&
               a.tint_weight == b.tint_weight && a.opacity == b.opacity &&
               a.shadow == b.shadow;
    }
    friend bool operator!=(const FrostMaterial& a,
                           const FrostMaterial& b) noexcept {
        return !(a == b);
    }
};

// Frost base plus the optical edge: a bounded refraction offset across an
// edge band of `edge_width` logical units, an optional dispersion of the
// sampling per color channel, a restrained highlight and a darker edge
// along the fixed scene-light direction (DESIGN.txt 7.3/7.4). All values
// are finite checked bounds, not a style policy.
struct GlassMaterial {
    FrostMaterial frost{};
    float edge_width = 0.0F;
    float max_offset = 0.0F;
    float dispersion = 0.0F;
    float highlight = 0.0F;
    float edge_darkening = 0.0F;

    friend bool operator==(const GlassMaterial& a,
                           const GlassMaterial& b) noexcept {
        return a.frost == b.frost && a.edge_width == b.edge_width &&
               a.max_offset == b.max_offset && a.dispersion == b.dispersion &&
               a.highlight == b.highlight &&
               a.edge_darkening == b.edge_darkening;
    }
    friend bool operator!=(const GlassMaterial& a,
                           const GlassMaterial& b) noexcept {
        return !(a == b);
    }
};

// Stable identity of an explicit material group: related optical shapes
// that are one logical functional cluster and may merge smoothly within a
// bounded proximity (DESIGN.txt 7.5). The id is supplied by the caller;
// generation-scoped view ids arrive with the view system phase.
struct MaterialGroupId {
    std::uint64_t value = 0;

    constexpr bool is_valid() const noexcept { return value != 0; }

    friend constexpr bool operator==(const MaterialGroupId& a,
                                     const MaterialGroupId& b) noexcept {
        return a.value == b.value;
    }
    friend constexpr bool operator!=(const MaterialGroupId& a,
                                     const MaterialGroupId& b) noexcept {
        return !(a == b);
    }
};

// The material description drawn by Painter::draw_material. It is a
// checked tagged value, not an extensible property graph: solid, frost
// and glass are the supported alternatives (ARCHITECTURE.txt 8.2). Colors
// are stored in the internal convention (linear light, premultiplied
// alpha); construct them with the Color factories naming the source
// encoding. Size and shape placement are supplied by the draw operation,
// not baked into the recipe.
class Material {
public:
    Material() = default;

    static Material solid(const SolidMaterial& solid) noexcept {
        Material material;
        material.is_solid_ = true;
        material.solid_ = solid;
        return material;
    }
    static Material frost(const FrostMaterial& frost) noexcept {
        Material material;
        material.is_frost_ = true;
        material.frost_ = frost;
        return material;
    }
    static Material glass(const GlassMaterial& glass) noexcept {
        Material material;
        material.is_glass_ = true;
        material.frost_ = glass.frost;
        material.optics_ = Optics{glass.edge_width, glass.max_offset,
                                   glass.dispersion, glass.highlight,
                                   glass.edge_darkening};
        return material;
    }

    bool is_solid() const noexcept { return is_solid_; }
    bool is_frost() const noexcept { return is_frost_; }
    bool is_glass() const noexcept { return is_glass_; }

    const SolidMaterial& solid() const noexcept { return solid_; }
    const FrostMaterial& frost() const noexcept { return frost_; }
    GlassMaterial glass() const noexcept {
        return GlassMaterial{frost_, optics_.edge_width, optics_.max_offset,
                             optics_.dispersion, optics_.highlight,
                             optics_.edge_darkening};
    }

    // Finite channels and in-range weights; a transparent solid material
    // is valid. Frost/glass additionally require a nonnegative blur sigma,
    // a tint weight within [0, 1] and an opacity within [0, 1]; glass
    // optical parameters must be nonnegative and the dispersion, highlight
    // and edge darkening within [0, 1].
    FLUIDO_API bool is_valid() const noexcept;

    // Conservative extra reach of the material's own effects beyond the
    // shape bounds, in logical units: the blur support (3 sigma), the
    // optical edge band, the bounded displacement and the shadow support
    // (3 sigma plus the offset). Solids contribute only their shadow.
    [[nodiscard]] FLUIDO_API float effect_reach() const noexcept;

    friend bool operator==(const Material& a, const Material& b) noexcept;
    friend bool operator!=(const Material& a, const Material& b) noexcept {
        return !(a == b);
    }

private:
    struct Optics {
        float edge_width = 0.0F;
        float max_offset = 0.0F;
        float dispersion = 0.0F;
        float highlight = 0.0F;
        float edge_darkening = 0.0F;
    };

    bool is_solid_ = false;
    bool is_frost_ = false;
    bool is_glass_ = false;
    SolidMaterial solid_{};
    FrostMaterial frost_{};
    Optics optics_{};
};

} // namespace fluido
