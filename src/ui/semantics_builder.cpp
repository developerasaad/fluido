// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The semantic snapshot builder (semantics_builder.hpp): the reading-order
// walk of the committed tree with composed presentation transforms, the
// per-view draft collection through describe_accessibility and the
// derived states (enabled, focusable, focused).

#include "semantics_builder.hpp"

#include <algorithm>

#include "tree.hpp"

#include <fluido/ui/container.hpp>
#include <fluido/ui/view.hpp>

namespace fluido {

namespace {

Rect mapped_bounds(const Transform& transform, const Size& size) noexcept {
    const Point corners[4] = {
        transform.map(Point{0.0F, 0.0F}),
        transform.map(Point{size.width, 0.0F}),
        transform.map(Point{size.width, size.height}),
        transform.map(Point{0.0F, size.height}),
    };
    Point min = corners[0];
    Point max = corners[0];
    for (const Point& corner : corners) {
        min.x = std::min(min.x, corner.x);
        min.y = std::min(min.y, corner.y);
        max.x = std::max(max.x, corner.x);
        max.y = std::max(max.y, corner.y);
    }
    return Rect{min, Size{max.x - min.x, max.y - min.y}};
}

} // namespace

SemanticSnapshot SemanticSnapshotBuilder::build(const Inputs& inputs) {
    SemanticSnapshot snapshot;
    snapshot.surface_ = inputs.surface;
    snapshot.generation_ = inputs.generation;
    View* root = inputs.tree.root();
    if (root == nullptr) {
        return snapshot;
    }
    collect_view(*root, inputs.tree, Transform{}, SemanticId{},
                 inputs.focused, snapshot.nodes_);
    snapshot.focused_ = std::nullopt;
    for (const SemanticNode& node : snapshot.nodes_) {
        if (node.states.has(SemanticState::Focused)) {
            snapshot.focused_ = node.id;
            break;
        }
    }
    return snapshot;
}

void SemanticSnapshotBuilder::collect_view(
    View& view, const ViewTree& tree, const Transform& surface_from_parent,
    const SemanticId& parent, ViewId focused,
    std::vector<SemanticNode>& nodes) {
    const Transform surface_from_view =
        surface_from_parent * tree.presentation_placement(view);
    const Rect bounds = mapped_bounds(surface_from_view, view.bounds().size);

    // The view's own semantic contribution.
    std::vector<SemanticDraft> drafts;
    drafts.reserve(1);
    AccessibilityBuilder builder(drafts);
    view.describe_accessibility(builder);

    SemanticId nearest_parent = parent;
    for (SemanticDraft& draft : drafts) {
        SemanticNode node;
        node.id = SemanticId{view.id().slot(), view.id().generation(),
                              draft.part};
        node.parent = parent;
        node.role = draft.role;
        node.name = std::move(draft.name);
        node.description = std::move(draft.description);
        node.states = draft.states;
        if (view.interaction_state() == InteractionState::Disabled) {
            node.states.set(SemanticState::Disabled);
        } else {
            node.states.set(SemanticState::Enabled);
        }
        node.states.set(SemanticState::Focusable);
        if (view.id() == focused) {
            node.states.set(SemanticState::Focused);
        }
        node.value_text = std::move(draft.value_text);
        node.value = draft.value;
        node.range = draft.range;
        node.actions = std::move(draft.actions);
        node.bounds = bounds;
        nodes.push_back(std::move(node));
        // A compound node's parts nest under the view's primary node for
        // reading order.
        nearest_parent = SemanticId{view.id().slot(),
                                    view.id().generation(), 0};
    }

    if (Container* container = dynamic_cast<Container*>(&view)) {
        for (const std::unique_ptr<View>& child : container->children()) {
            if (child == nullptr ||
                child->visibility() != Visibility::Visible) {
                continue; // hidden and reserved subtrees are not semantic
            }
            if (!child->is_effectively_visible()) {
                continue;
            }
            collect_view(*child, tree, surface_from_view, nearest_parent,
                         focused, nodes);
        }
    }
}

} // namespace fluido
