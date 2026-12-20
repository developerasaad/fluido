// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/ui/container.hpp>

#include <algorithm>
#include <utility>

#include "tree.hpp"

namespace fluido {

Container::Container() = default;

// The layout overrides below define the plain grouping behavior.

const std::vector<std::unique_ptr<View>>& Container::children()
    const noexcept {
    return children_;
}

Size Container::measure(const Constraints& constraints,
                        const LayoutContext& context) {
    // Plain grouping: every child measures under the full constraints,
    // the content is the largest child.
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

void Container::arrange(const Rect& rect, const LayoutContext& context) {
    View::arrange(rect, context);
    for (const std::unique_ptr<View>& child : children()) {
        if (child == nullptr || child->visibility() == Visibility::Hidden) {
            continue;
        }
        context.arrange_child(*child, rect);
    }
}

void Container::paint(Painter&, const PaintContext&) const {
    // A plain container draws nothing itself.
}

Result<void> Container::add(std::unique_ptr<View> child) {
    if (child == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Container::add: the child must not be null"));
    }
    if (child->is_attached()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Container::add: the child is attached; use the ownership "
            "transfer (take) to reparent"));
    }
    if (tree_ == nullptr) {
        // Unattached construction: plain storage; the subtree receives
        // identities when an ancestor root attaches.
        children_.push_back(std::move(child));
        on_child_added(*children_.back());
        return {};
    }
    if (tree_->deferring()) {
        tree_->defer_add(*this, std::move(child));
        return {};
    }
    tree_->attach_now(*this, std::move(child));
    invalidate_layout();
    return {};
}

Result<std::unique_ptr<View>> Container::take(ViewId child) {
    if (!child.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Container::take: the child identity is required"));
    }
    if (tree_ == nullptr) {
        // Unattached: search the stored children by identity (unattached
        // children have no identity, so the removal path is remove_now's).
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Container::take: the container is not attached"));
    }
    if (tree_->deferring()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Container::take: ownership transfer waits for the safe "
            "mutation boundary"));
    }
    for (auto it = children_.begin(); it != children_.end(); ++it) {
        if (*it != nullptr && (*it)->id() == child) {
            std::unique_ptr<View> taken = std::move(*it);
            children_.erase(it);
            tree_->detach_subtree(*taken);
            on_child_removed(*taken);
            invalidate_layout();
            return taken;
        }
    }
    return std::unexpected(Error(
        ErrorCode::InvalidHandle,
        "Container::take: no child of this container carries that id"));
}

Result<void> Container::remove(ViewId child) {
    if (!child.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Container::remove: the child identity is required"));
    }
    if (tree_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Container::remove: the container is not attached"));
    }
    if (tree_->deferring()) {
        // The identity becomes unavailable immediately; the destruction
        // happens at the safe boundary.
        tree_->defer_remove(*this, child);
        return {};
    }
    tree_->remove_now(*this, child);
    invalidate_layout();
    return {};
}

void Container::on_child_added(View&) {
    invalidate_layout();
}

void Container::on_child_removed(View&) {}

void Container::note_child_changes() {
    invalidate_layout();
}

} // namespace fluido
