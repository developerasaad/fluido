// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The panel: a functional surface-role background with one content area
// (the panel content inset of the density metrics).

#include <fluido/ui/panel.hpp>

#include <algorithm>

#include <fluido/graphics/painter.hpp>
#include <fluido/graphics/shape.hpp>

namespace fluido {

namespace {

// Role radius of the shape family (DESIGN.txt section 6.4).
float role_radius(const AppearanceSnapshot& appearance, SurfaceRole role) {
    const ShapeRadii& radii = appearance.radii();
    switch (role) {
    case SurfaceRole::FloatingPanel:
    case SurfaceRole::Overlay:
        return radii.floating_panel;
    case SurfaceRole::Control:
    case SurfaceRole::InteractiveHighlight:
        return radii.control;
    case SurfaceRole::RaisedContent:
        return radii.raised_content;
    case SurfaceRole::Content:
    case SurfaceRole::Navigation:
    default:
        return radii.raised_content;
    }
}

} // namespace

Panel::Panel() = default;

void Panel::set_surface_role(SurfaceRole role) {
    if (role_ == role) {
        return;
    }
    role_ = role;
    invalidate_paint();
}

SurfaceRole Panel::surface_role() const noexcept { return role_; }

Size Panel::measure(const Constraints& constraints,
                    const LayoutContext& context) {
    const float inset = context.appearance().density().panel_content_inset;
    const Insets pad{inset, inset, inset, inset};
    const Constraints content = constraints.inset(pad);
    if (!content.is_valid()) {
        return Size{};
    }
    float width = 0.0F;
    float height = 0.0F;
    for (const std::unique_ptr<View>& child : children()) {
        if (child == nullptr || child->visibility() == Visibility::Hidden) {
            continue;
        }
        const Size measured = context.measure_child(*child, content);
        width = std::max(width, measured.width);
        height = std::max(height, measured.height);
    }
    return Size{
        std::clamp(width + pad.horizontal(), constraints.minimum.width,
                   constraints.maximum.width),
        std::clamp(height + pad.vertical(), constraints.minimum.height,
                   constraints.maximum.height)};
}

void Panel::arrange(const Rect& rect, const LayoutContext& context) {
    View::arrange(rect, context);
    const float inset = context.appearance().density().panel_content_inset;
    const Rect content = rect.inset(
        Insets{inset, inset, inset, inset});
    if (content.is_empty()) {
        return;
    }
    for (const std::unique_ptr<View>& child : children()) {
        if (child == nullptr || child->visibility() == Visibility::Hidden) {
            continue;
        }
        context.arrange_child(*child, content);
    }
}

void Panel::paint(Painter& painter, const PaintContext& context) const {
    const float radius =
        role_radius(context.appearance(), role_);
    painter.draw_material(
        Shape::rounded_rect(Rect{Point{}, context.bounds().size}, radius),
        context.appearance().material_for(role_));
}

} // namespace fluido
