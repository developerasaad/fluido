// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/ui/view.hpp>

#include <cmath>
#include <utility>

#include "semantics_builder.hpp"
#include "tree.hpp"

namespace fluido {

View::View() = default;

View::~View() {
    // An attached view is destroyed only by its owner (the tree/container
    // at the safe boundary); an unattached one simply goes away.
}

ViewId View::id() const noexcept { return id_; }

View* View::parent() const noexcept { return parent_; }

Rect View::bounds() const noexcept { return bounds_; }

SurfaceId View::surface_id() const noexcept { return surface_; }

void View::set_layout(LayoutProperties properties) {
    if (!properties.is_valid()) {
        return;
    }
    layout_properties_ = std::move(properties);
    invalidate_layout();
}

void View::set_enabled(bool enabled) {
    if (enabled_ == enabled) {
        return;
    }
    enabled_ = enabled;
    invalidate_paint();
    // The disabled state is semantic information.
    invalidate_accessibility();
}

void View::set_visibility(Visibility visibility) {
    if (visibility_ == visibility) {
        return;
    }
    visibility_ = visibility;
    // Hidden changes layout; reserved changes paint and hit testing only.
    invalidate_layout();
    // Hidden and reserved subtrees leave the semantic tree.
    invalidate_accessibility();
}

void View::set_transform(Transform transform) {
    if (!transform.is_finite() || transform == transform_) {
        return;
    }
    const Transform old = transform_;
    transform_ = transform;
    if (tree_ != nullptr && tree_->active_transaction() != nullptr) {
        tree_->note_property_change(*this, AnimatedProperty::PositionX,
                                    double(old.dx()),
                                    double(transform_.dx()));
        tree_->note_property_change(*this, AnimatedProperty::PositionY,
                                    double(old.dy()),
                                    double(transform_.dy()));
    }
    invalidate_paint();
}

void View::set_opacity(float opacity) {
    if (!(opacity >= 0.0F) || !(opacity <= 1.0F) || !std::isfinite(opacity) ||
        opacity == opacity_) {
        return;
    }
    const float old = opacity_;
    opacity_ = opacity;
    if (tree_ != nullptr && tree_->active_transaction() != nullptr) {
        tree_->note_property_change(*this, AnimatedProperty::Opacity,
                                    double(old), double(opacity_));
    }
    invalidate_paint();
}

InteractionState View::interaction_state() const noexcept {
    if (!enabled_) {
        return InteractionState::Disabled;
    }
    for (View* ancestor = parent_; ancestor != nullptr;
         ancestor = ancestor->parent_) {
        if (!ancestor->enabled_) {
            return InteractionState::Disabled;
        }
    }
    return InteractionState::Enabled;
}

float View::content_baseline() const noexcept {
    return bounds_.size.height;
}

bool View::is_effectively_visible() const noexcept {
    if (visibility_ != Visibility::Visible) {
        return false;
    }
    for (View* ancestor = parent_; ancestor != nullptr;
         ancestor = ancestor->parent_) {
        if (ancestor->visibility_ != Visibility::Visible) {
            return false;
        }
    }
    return true;
}

void View::set_accessibility(AccessibilityProperties properties) {
    accessibility_ = std::move(properties);
    invalidate_accessibility();
}

TextBuffer* View::editing_model() noexcept { return nullptr; }

std::optional<Rect> View::editing_caret_rect() const noexcept {
    return std::nullopt;
}

bool View::on_accessibility_action(const AccessibilityAction&) {
    return false;
}

void View::describe_accessibility(AccessibilityBuilder& builder) const {
    // The default contribution: one node when the view carries explicit
    // accessibility properties, nothing for a plain (potentially purely
    // decorative) view.
    if (accessibility_.decorative) {
        return;
    }
    if (!accessibility_.name.empty() || accessibility_.role.has_value()) {
        SemanticDraft draft;
        draft.role = accessibility_.role.value_or(SemanticRole::Generic);
        draft.name = accessibility_.name;
        draft.description = accessibility_.description;
        builder.add_node(std::move(draft));
    }
}

EventResult View::on_event(const InputEvent&, EventContext&) {
    return EventResult::Unhandled;
}

void View::on_attach() {}

void View::on_detach() {}

void View::arrange(const Rect& rect, const LayoutContext&) {
    if (rect == bounds_) {
        return;
    }
    bounds_ = rect;
    invalidate_paint();
}

void View::invalidate_layout() {
    layout_dirty_ = true;
    paint_dirty_ = true;
    if (tree_ != nullptr) {
        tree_->note_layout_invalidated();
        tree_->note_paint_invalidated();
    }
}

void View::invalidate_paint() {
    paint_dirty_ = true;
    if (tree_ != nullptr) {
        tree_->note_paint_invalidated();
    }
}

void View::invalidate_accessibility() {
    if (tree_ != nullptr) {
        tree_->note_semantics_invalidated();
    }
}

} // namespace fluido
