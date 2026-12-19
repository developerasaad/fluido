// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <fluido/foundation/geometry.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Shape kinds with analytic coverage in the renderer. The continuous
// corner approximation of the design system is not supported in this phase;
// RoundedRectangle is the standard four-arc rounded rectangle.
enum class ShapeKind {
    Rectangle,
    RoundedRectangle,
    Ellipse,
};

// A shape is the geometry of a material draw: a rectangle, rounded
// rectangle or ellipse inscribed in bounds. corner_radius applies to
// RoundedRectangle only and is clamped to half the smaller bounds extent
// at validation. The shape is a value description; the painter supplies
// transforms and the material supplies the appearance.
struct Shape {
    ShapeKind kind = ShapeKind::Rectangle;
    Rect bounds{};
    float corner_radius = 0.0F;

    static FLUIDO_API Shape rectangle(const Rect& bounds) noexcept;
    static FLUIDO_API Shape rounded_rect(const Rect& bounds,
                                         float corner_radius) noexcept;
    static FLUIDO_API Shape ellipse(const Rect& bounds) noexcept;

    // Finite bounds with a nonnegative extent; a degenerate (zero-extent)
    // shape is valid but covers no area.
    FLUIDO_API bool is_valid() const noexcept;

    friend bool operator==(const Shape& a, const Shape& b) noexcept {
        return a.kind == b.kind && a.bounds == b.bounds &&
               a.corner_radius == b.corner_radius;
    }
    friend bool operator!=(const Shape& a, const Shape& b) noexcept {
        return !(a == b);
    }
};

} // namespace fluido
