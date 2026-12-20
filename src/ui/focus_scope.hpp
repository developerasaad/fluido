// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private ui domain header: the per-surface focus scope (ARCHITECTURE.txt
// section 6.1): deterministic tab order over the eligible attached views
// and the checked focused identity.

#include <fluido/foundation/error.hpp>
#include <fluido/foundation/identity.hpp>

// Export control for the designated seam (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

class View;
class ViewTree;

class FocusScope {
public:
    FocusScope() = default;

    // The focused identity (checked against the tree at use).
    ViewId focused_id() const noexcept { return focused_; }

    // Sets focus to an attached, visible, enabled view; clearing the old
    // focus first. Invalid or ineligible ids fail.
    FLUIDO_API [[nodiscard]] Result<void> set_focus(ViewTree& tree, ViewId id);

    // Tab/Shift-Tab traversal over the eligible views in attachment
    // order. Returns the newly focused view (null when no eligible view
    // exists).
    FLUIDO_API View* focus_next(ViewTree& tree);
    FLUIDO_API View* focus_previous(ViewTree& tree);

    void clear() noexcept { focused_ = ViewId{}; }

    // Drops the focus when the focused view is gone, hidden, disabled or
    // pending removal.
    FLUIDO_API void validate(ViewTree& tree);

private:
    ViewId focused_{};
};

} // namespace fluido
