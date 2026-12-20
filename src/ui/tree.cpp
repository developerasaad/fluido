// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "tree.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fluido {
ViewTree::ViewTree(Timeline* timeline) : timeline_(timeline) {}

void ViewTree::set_surface(SurfaceId id) noexcept {
    surface_ = id;
    if (root_ == nullptr) {
        return;
    }
    walk_views(*root_, [id](View& view) { view.surface_ = id; });
}

ViewTree::~ViewTree() {
    // The owning surface may already have destroyed its other services
    // (the tree is one member of its impl): the timeline link is not
    // usable during the tree's own destruction.
    timeline_ = nullptr;
    if (root_ != nullptr) {
        detach_subtree(*root_);
    }
}

void ViewTree::set_root(std::unique_ptr<View> root) {
    if (root_ != nullptr) {
        detach_subtree(*root_);
        root_ = nullptr;
    }
    if (root == nullptr) {
        layout_work_ = true;
        paint_work_ = true;
        return;
    }
    root_ = std::move(root);
    register_subtree(*root_, nullptr);
    layout_work_ = true;
    paint_work_ = true;
}

std::unique_ptr<View> ViewTree::take_root() {
    if (root_ == nullptr) {
        return nullptr;
    }
    std::unique_ptr<View> taken = std::move(root_);
    detach_subtree(*taken);
    layout_work_ = true;
    paint_work_ = true;
    return taken;
}

View* ViewTree::find(ViewId id) noexcept {
    if (id.slot() == 0 || id.slot() > slots_.size()) {
        return nullptr;
    }
    const Slot& slot = slots_[id.slot() - 1];
    if (slot.view == nullptr || slot.generation != id.generation()) {
        return nullptr;
    }
    if (slot.view->removal_pending_) {
        return nullptr; // removal requested: logically unavailable
    }
    return slot.view;
}

const View* ViewTree::find(ViewId id) const noexcept {
    return const_cast<ViewTree*>(this)->find(id);
}

void ViewTree::begin_deferral() { ++defer_depth_; }

void ViewTree::end_deferral() {
    if (defer_depth_ > 0) {
        --defer_depth_;
    }
    if (defer_depth_ == 0) {
        process_pending();
    }
}

void ViewTree::defer_add(Container& parent, std::unique_ptr<View> child) {
    Mutation mutation;
    mutation.kind = Mutation::Kind::AddChild;
    mutation.parent = &parent;
    mutation.child = std::move(child);
    pending_.push_back(std::move(mutation));
}

void ViewTree::defer_remove(Container& parent, ViewId child) {
    Mutation mutation;
    mutation.kind = Mutation::Kind::RemoveChild;
    mutation.parent = &parent;
    mutation.child_id = child;
    pending_.push_back(std::move(mutation));
    // The identity becomes unavailable immediately; the actual detach and
    // destruction happen at the safe boundary.
    if (View* view = find(child)) {
        mark_pending_removal(*view, true);
    }
}

void ViewTree::process_pending() {
    if (defer_depth_ > 0) {
        return; // still inside a dispatch/traversal
    }
    std::vector<Mutation> queue = std::move(pending_);
    pending_.clear();
    for (Mutation& mutation : queue) {
        switch (mutation.kind) {
        case Mutation::Kind::AddChild:
            if (mutation.child != nullptr && mutation.parent != nullptr) {
                attach_now(*mutation.parent, std::move(mutation.child));
            }
            break;
        case Mutation::Kind::RemoveChild:
            if (mutation.parent != nullptr) {
                remove_now(*mutation.parent, mutation.child_id);
            }
            break;
        }
    }
    if (!queue.empty()) {
        layout_work_ = true;
        paint_work_ = true;
        semantics_work_ = true;
    }
}

void ViewTree::attach_now(Container& parent, std::unique_ptr<View> child) {
    if (child == nullptr) {
        return;
    }
    if (child->tree_ != nullptr || child->parent_ != nullptr) {
        return; // already attached: rejected before queueing
    }
    if (root_ == nullptr) {
        return; // the tree has no root: nothing can attach below it
    }
    View& added = *child;
    parent.children_.push_back(std::move(child));
    register_subtree(added, &parent);
    layout_work_ = true;
    paint_work_ = true;
    semantics_work_ = true;
    parent.on_child_added(added);
}

void ViewTree::remove_now(Container& parent, ViewId child) {
    std::unique_ptr<View> removed;
    for (auto it = parent.children_.begin(); it != parent.children_.end();
         ++it) {
        if (*it != nullptr && (*it)->id() == child) {
            removed = std::move(*it);
            parent.children_.erase(it);
            break;
        }
    }
    if (removed == nullptr) {
        return;
    }
    detach_subtree(*removed);
    parent.on_child_removed(*removed);
    // `removed` destroys the subtree here, at the safe boundary.
}

ViewId ViewTree::register_subtree(View& view, View* parent) {
    view.parent_ = parent;
    view.tree_ = this;
    view.surface_ = surface_;
    ++attached_;

    std::uint32_t slot = 0;
    if (!free_slots_.empty()) {
        slot = free_slots_.back();
        free_slots_.pop_back();
    } else {
        slot = static_cast<std::uint32_t>(slots_.size()) + 1;
        slots_.push_back(Slot{nullptr, 1});
    }
    view.id_ = ViewId{slot, slots_[slot - 1].generation};
    slots_[slot - 1].view = &view;

    view.on_attach();
    view.removal_pending_ = false;

    if (Container* container = dynamic_cast<Container*>(&view)) {
        for (const std::unique_ptr<View>& child : container->children_) {
            if (child != nullptr) {
                register_subtree(*child, container);
            }
        }
    }
    return view.id_;
}

void ViewTree::detach_subtree(View& view) {
    if (Container* container = dynamic_cast<Container*>(&view)) {
        for (const std::unique_ptr<View>& child : container->children_) {
            if (child != nullptr) {
                detach_subtree(*child);
            }
        }
    }
    view.on_detach();
    if (view.id_.slot() != 0 && view.id_.slot() <= slots_.size()) {
        Slot& slot = slots_[view.id_.slot() - 1];
        if (slot.view == &view) {
            slot.view = nullptr;
            slot.generation += 1; // future ids of this slot differ
            free_slots_.push_back(view.id_.slot());
        }
    }
    if (attached_ > 0) {
        --attached_;
    }
    // A detached subtree's scheduled animation is cancelled at this
    // boundary: no channel keeps scheduling work for a dead target
    // (ARCHITECTURE.txt section 3).
    if (timeline_ != nullptr && view.id_ != ViewId{}) {
        timeline_->untrack_target(target_of(view));
    }
    view.id_ = ViewId{};
    view.surface_ = SurfaceId{};
    view.parent_ = nullptr;
    view.tree_ = nullptr;
    view.removal_pending_ = false;
}

void ViewTree::mark_pending_removal(View& view, bool pending) {
    walk_views(view, [pending](View& descendant) {
        descendant.removal_pending_ = pending;
    });
}

void ViewTree::invalidate_all_layout() {
    if (root_ == nullptr) {
        layout_work_ = true;
        semantics_work_ = true;
        return;
    }
    walk_views(*root_, [](View& view) {
        view.layout_dirty_ = true;
        view.paint_dirty_ = true;
    });
    layout_work_ = true;
    paint_work_ = true;
    semantics_work_ = true;
}

void ViewTree::invalidate_all_paint() {
    if (root_ == nullptr) {
        paint_work_ = true;
        return;
    }
    walk_views(*root_, [](View& view) { view.paint_dirty_ = true; });
    paint_work_ = true;
}

void ViewTree::run_layout(const Constraints& constraints,
                          LayoutDirection direction, float scale,
                          TextSystem* text,
                          const AppearanceSnapshot* appearance) {
    if (root_ == nullptr) {
        layout_work_ = false;
        return;
    }
    LayoutContext context(this, direction, scale, text, appearance);
    // The root measurement runs first; the arrangement fills the bounded
    // constraint extent (the surface logical size) or the measured
    // content size when the constraints are unbounded.
    const Size root_size = context.measure_child(*root_, constraints);
    const float kUnbounded = std::numeric_limits<float>::max();
    const bool width_bounded = constraints.maximum.width < kUnbounded;
    const bool height_bounded = constraints.maximum.height < kUnbounded;
    const Rect root_rect{Point{},
                          Size{width_bounded ? constraints.maximum.width
                                            : root_size.width,
                               height_bounded ? constraints.maximum.height
                                              : root_size.height}};
    context.arrange_child(*root_, root_rect);
}

void ViewTree::settle_layout() {
    if (root_ == nullptr) {
        layout_work_ = false;
        return;
    }
    walk_views(*root_, [](View& view) { view.layout_dirty_ = false; });
    layout_work_ = false;
}

Transform ViewTree::effective_local_transform(
    const View& view) const noexcept {
    Transform transform = view.transform();
    if (timeline_ == nullptr || !view.id().is_valid()) {
        return transform;
    }
    const AnimationTarget target = target_of(view);
    const bool animating_x =
        timeline_->is_animating(target, AnimatedProperty::PositionX);
    const bool animating_y =
        timeline_->is_animating(target, AnimatedProperty::PositionY);
    if (animating_x || animating_y) {
        // The animated position channels replace the translation while
        // they run; the rest of the transform stays authored.
        return Transform::from_rows(
            transform.m11(), transform.m12(), transform.m21(),
            transform.m22(),
            animating_x
                ? float(timeline_->state(target, AnimatedProperty::PositionX)
                             .value)
                : transform.dx(),
            animating_y
                ? float(timeline_->state(target, AnimatedProperty::PositionY)
                             .value)
                : transform.dy());
    }
    return transform;
}

Transform ViewTree::presentation_placement(
    const View& view) const noexcept {
    return Transform::translation(view.bounds().origin.x,
                                 view.bounds().origin.y) *
           effective_local_transform(view);
}

} // namespace fluido
