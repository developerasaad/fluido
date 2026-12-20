// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The overlay: children share the whole content area, each positioned by
// its own alignment; later children paint above earlier ones.

#include <fluido/ui/overlay.hpp>

#include <algorithm>

namespace fluido {

Overlay::Overlay() = default;

Size Overlay::measure(const Constraints& constraints,
                      const LayoutContext& context) {
    // Every child measures under the full constraints; the overlay's
    // content is the largest child.
    float width = 0.0F;
    float height = 0.0F;
    for (const std::unique_ptr<View>& child : children()) {
        if (child == nullptr || child->visibility() == Visibility::Hidden) {
            continue;
        }
        const Size measured = context.measure_child(*child, constraints);
        width = std::max(width, measured.width);
        height = std::max(height, measured.height);
    }
    return Size{std::clamp(width, constraints.minimum.width,
                          constraints.maximum.width),
                std::clamp(height, constraints.minimum.height,
                           constraints.maximum.height)};
}

void Overlay::arrange(const Rect& rect, const LayoutContext& context) {
    View::arrange(rect, context);
    for (const std::unique_ptr<View>& child : children()) {
        if (child == nullptr || child->visibility() == Visibility::Hidden) {
            continue;
        }
        // Per-child aligned placement inside the full rect: re-measure so
        // alignment uses the content's intrinsic size at this extent.
        const Size measured = context.measure_child(
            *child, Constraints::unbounded().narrowed(rect.size));
        float x = rect.origin.x;
        float y = rect.origin.y;
        const CrossAxisAlignment cross = child->layout_properties().cross_alignment;
        if (cross == CrossAxisAlignment::Center) {
            x += (rect.size.width - measured.width) * 0.5F;
        } else if (cross == CrossAxisAlignment::End) {
            x += rect.size.width - measured.width;
        }
        const MainAxisAlignment main =
            child->layout_properties().main_alignment;
        if (main == MainAxisAlignment::Center) {
            y += (rect.size.height - measured.height) * 0.5F;
        } else if (main == MainAxisAlignment::End) {
            y += rect.size.height - measured.height;
        }
        context.arrange_child(
            *child, Rect{Point{x, y}, Size{measured.width, measured.height}});
    }
}

void Overlay::paint(Painter&, const PaintContext&) const {
    // Pure container: children paint in insertion order (the walker), with
    // no background and no clip of their own.
}

} // namespace fluido
