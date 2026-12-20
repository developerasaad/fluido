// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private ui domain header: the per-surface input router
// (ARCHITECTURE.txt section 6.1). Hit tests against the committed
// presentation geometry (arranged bounds, transforms and the non-
// invertibility rule), tracks hover and capture per seat, dispatches in
// capture -> target -> bubble order and defers tree mutations to the safe
// boundary.

#include <cstdint>
#include <unordered_map>

#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/input/command.hpp>
#include <fluido/input/event.hpp>
#include <fluido/ui/event_context.hpp>

namespace fluido {

class EventContext;
class FocusScope;
class ViewTree;

class InputRouter {
public:
    FLUIDO_API InputRouter() = default;

    // Routes one event through the tree and focus scope. The tree's
    // geometry must be the committed presentation (the caller runs the
    // pending layout before dispatch). Returns the target that consumed
    // the event (null when none).
    FLUIDO_API View* dispatch(const InputEvent& event, ViewTree& tree,
                  FocusScope& focus);

    // Recomputes the hover after a geometry change with the last known
    // pointer position of each seat (stationary pointer, new geometry).
    FLUIDO_API void recompute_hover(ViewTree& tree);

private:
    struct SeatState {
        Point last_position{};
        ViewId hover{};
        ViewId capture{};
        bool inside = false;
    };

    View* hit_test(ViewTree& tree, const Point& point);
    // One direct dispatch of an event to a single view at a phase (the
    // derived enter/leave pair).
    void dispatch_direct(const ViewTree& tree, View& view,
                         const InputEvent& event,
                         EventContext::Phase phase);
    View* dispatch_pointer(const InputEvent& event, ViewTree& tree,
                          FocusScope& focus, SeatState& seat);
    View* dispatch_key(const InputEvent& event, ViewTree& tree,
                      FocusScope& focus);
    View* dispatch_scroll(const InputEvent& event, ViewTree& tree,
                          SeatState& seat);
    void update_hover(ViewTree& tree, SeatState& seat, View* target,
                      const InputEvent& original);

    std::unordered_map<std::uint32_t, SeatState> seats_;
};

} // namespace fluido
