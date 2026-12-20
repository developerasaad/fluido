// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The decorative divider: a one-logical-unit rule of the semantic
// separator color across the available cross extent.

#include <fluido/ui/divider.hpp>

#include <algorithm>

#include <fluido/graphics/painter.hpp>

namespace fluido {

Divider::Divider(Axis axis) : axis_(axis) {}

Axis Divider::axis() const noexcept { return axis_; }

Size Divider::measure(const Constraints& constraints,
                      const LayoutContext& context) {
    (void)context;
    const float thickness = 1.0F;
    if (axis_ == Axis::Horizontal) {
        return Size{std::clamp(constraints.maximum.width,
                               constraints.minimum.width,
                               constraints.maximum.width),
                    std::clamp(thickness, constraints.minimum.height,
                               constraints.maximum.height)};
    }
    return Size{std::clamp(thickness, constraints.minimum.width,
                           constraints.maximum.width),
                std::clamp(constraints.maximum.height,
                           constraints.minimum.height,
                           constraints.maximum.height)};
}

void Divider::paint(Painter& painter, const PaintContext& context) const {
    const Color color = context.appearance().colors().separator_decorative;
    painter.fill_rect(Rect{Point{}, context.bounds().size}, color);
}

} // namespace fluido
