// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/graphics/shape.hpp>

namespace fluido {

Shape Shape::rectangle(const Rect& bounds) noexcept {
    Shape shape;
    shape.kind = ShapeKind::Rectangle;
    shape.bounds = bounds;
    return shape;
}

Shape Shape::rounded_rect(const Rect& bounds, float corner_radius) noexcept {
    Shape shape;
    shape.kind = ShapeKind::RoundedRectangle;
    shape.bounds = bounds;
    shape.corner_radius = corner_radius < 0.0F ? 0.0F : corner_radius;
    return shape;
}

Shape Shape::ellipse(const Rect& bounds) noexcept {
    Shape shape;
    shape.kind = ShapeKind::Ellipse;
    shape.bounds = bounds;
    return shape;
}

bool Shape::is_valid() const noexcept {
    return bounds.is_valid() &&
           (kind != ShapeKind::RoundedRectangle ||
            (corner_radius >= 0.0F && std::isfinite(corner_radius)));
}

} // namespace fluido
