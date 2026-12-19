// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <fluido/foundation/color.hpp>
#include <fluido/foundation/geometry.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Opaque material value: a plain premultiplied linear color. Additional
// material alternatives (frost and glass) join this tagged value in the
// phase that implements their optics; the drawing pipeline stays the same
// Material type.
struct SolidMaterial {
    Color color{};

    friend bool operator==(const SolidMaterial& a,
                            const SolidMaterial& b) noexcept {
        return a.color == b.color;
    }
    friend bool operator!=(const SolidMaterial& a,
                           const SolidMaterial& b) noexcept {
        return !(a == b);
    }
};

// The material description drawn by Painter::draw_material. It is a
// checked tagged value, not an extensible property graph. The color is
// stored in the internal convention (linear light, premultiplied alpha);
// construct it with the Color factories named for the source encoding.
class Material {
public:
    Material() = default;

    static Material solid(const SolidMaterial& solid) noexcept {
        Material material;
        material.is_solid_ = true;
        material.solid_ = solid;
        return material;
    }

    bool is_solid() const noexcept { return is_solid_; }
    const SolidMaterial& solid() const noexcept { return solid_; }

    // Finite channels; a transparent solid material is valid.
    bool is_valid() const noexcept {
        const Color& c = solid_.color;
        return c.red() == c.red() && c.green() == c.green() &&
               c.blue() == c.blue() && c.alpha() == c.alpha();
    }

    friend bool operator==(const Material& a, const Material& b) noexcept {
        return a.is_solid_ == b.is_solid_ && a.solid_ == b.solid_;
    }
    friend bool operator!=(const Material& a, const Material& b) noexcept {
        return !(a == b);
    }

private:
    bool is_solid_ = false;
    SolidMaterial solid_{};
};

} // namespace fluido
