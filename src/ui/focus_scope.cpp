// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "focus_scope.hpp"

#include "tree.hpp"

#include <vector>

namespace fluido {

namespace {

// Focus eligibility: attached (a live checked id), visible and enabled.
bool eligible_for_focus(ViewTree& tree, const View& view) noexcept {
    return view.id().is_valid() && tree.find(view.id()) == &view &&
           view.visibility() == Visibility::Visible &&
           view.interaction_state() == InteractionState::Enabled;
}

} // namespace

Result<void> FocusScope::set_focus(ViewTree& tree, ViewId id) {
    if (!id.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "FocusScope::set_focus: an identity is required"));
    }
    View* view = tree.find(id);
    if (view == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "FocusScope::set_focus: the view id is stale"));
    }
    if (!eligible_for_focus(tree, *view)) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "FocusScope::set_focus: the view is hidden or disabled"));
    }
    if (focused_ != id) {
        focused_ = id;
        // The Focused semantic state moves with the focus.
        tree.note_semantics_invalidated();
    }
    return {};
}

View* FocusScope::focus_next(ViewTree& tree) {
    // Eligible views in attachment order; Tab moves forward.
    std::vector<View*> eligible;
    if (tree.root() != nullptr) {
        walk_views(*tree.root(), [&](View& view) {
            if (eligible_for_focus(tree, view)) {
                eligible.push_back(&view);
            }
        });
    }
    if (eligible.empty()) {
        focused_ = ViewId{};
        tree.note_semantics_invalidated();
        return nullptr;
    }
    std::size_t index = 0;
    for (std::size_t i = 0; i < eligible.size(); ++i) {
        if (eligible[i]->id() == focused_) {
            index = i;
            break;
        }
    }
    const std::size_t next =
        focused_.is_valid() ? (index + 1) % eligible.size() : 0;
    focused_ = eligible[next]->id();
    tree.note_semantics_invalidated();
    return eligible[next];
}

View* FocusScope::focus_previous(ViewTree& tree) {
    std::vector<View*> eligible;
    if (tree.root() != nullptr) {
        walk_views(*tree.root(), [&](View& view) {
            if (eligible_for_focus(tree, view)) {
                eligible.push_back(&view);
            }
        });
    }
    if (eligible.empty()) {
        focused_ = ViewId{};
        tree.note_semantics_invalidated();
        return nullptr;
    }
    std::size_t index = eligible.size();
    for (std::size_t i = 0; i < eligible.size(); ++i) {
        if (eligible[i]->id() == focused_) {
            index = i;
            break;
        }
    }
    const std::size_t previous =
        focused_.is_valid() && index < eligible.size()
            ? (index + eligible.size() - 1) % eligible.size()
            : eligible.size() - 1;
    focused_ = eligible[previous]->id();
    tree.note_semantics_invalidated();
    return eligible[previous];
}

void FocusScope::validate(ViewTree& tree) {
    if (!focused_.is_valid()) {
        return;
    }
    View* view = tree.find(focused_);
    if (view == nullptr || !eligible_for_focus(tree, *view)) {
        focused_ = ViewId{};
        tree.note_semantics_invalidated();
    }
}

} // namespace fluido
