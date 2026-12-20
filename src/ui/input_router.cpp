// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "input_router.hpp"

#include <vector>

#include "focus_scope.hpp"
#include "tree.hpp"

#include <vector>

#include <fluido/ui/container.hpp>
#include <fluido/ui/event_context.hpp>

namespace fluido {

namespace {

// Local placement of a child inside its parent's space.
Transform child_placement(const View& child) noexcept {
    return Transform::translation(child.bounds().origin.x,
                                  child.bounds().origin.y) *
           child.transform();
}

// Maps the parent-space point into the child's local space; false when
// the placement is noninvertible (never interactive).
bool map_into_child(const View& child, const Point& parent_point,
                     Point& local_point) noexcept {
    const Result<Transform> inverse = child_placement(child).inverted();
    if (!inverse.has_value()) {
        return false;
    }
    local_point = (*inverse).map(parent_point);
    return true;
}

// The local bounds hit test.
bool local_contains(const View& child, const Point& local) noexcept {
    return Rect{Point{}, child.bounds().size}.contains(local);
}

bool hit_testable(const View& view) noexcept {
    return view.is_effectively_visible() &&
           view.interaction_state() == InteractionState::Enabled;
}

// Ancestor chain of a view, root first.
std::vector<View*> ancestors_of(View& view) {
    std::vector<View*> chain;
    for (View* ancestor = view.parent(); ancestor != nullptr;
         ancestor = ancestor->parent()) {
        chain.insert(chain.begin(), ancestor);
    }
    return chain;
}

// Maps the surface point to a view's local space through the ancestor
// placements; returns false when any step is noninvertible.
bool map_to_view_local(View& view, const Point& surface_point,
                       Point& local_point) noexcept {
    std::vector<View*> chain = ancestors_of(view);
    chain.push_back(&view);
    Point current = surface_point;
    for (std::size_t i = 0; i + 1 < chain.size(); ++i) {
        Point child_local{};
        if (!map_into_child(*chain[i + 1], current, child_local)) {
            return false;
        }
        current = child_local;
    }
    local_point = current;
    return true;
}

} // namespace

View* InputRouter::dispatch(const InputEvent& event, ViewTree& tree,
                            FocusScope& focus) {
    if (!event.is_valid()) {
        return nullptr;
    }
    SeatState& seat = seats_[event.seat.value];
    tree.begin_deferral();
    View* target = nullptr;
    switch (event.kind) {
    case InputEvent::Kind::PointerEnter:
    case InputEvent::Kind::PointerLeave:
    case InputEvent::Kind::PointerMove:
    case InputEvent::Kind::PointerPress:
    case InputEvent::Kind::PointerRelease:
    case InputEvent::Kind::PointerCancel:
        target = dispatch_pointer(event, tree, focus, seat);
        break;
    case InputEvent::Kind::KeyDown:
    case InputEvent::Kind::KeyUp:
    case InputEvent::Kind::KeyRepeat:
        target = dispatch_key(event, tree, focus);
        break;
    case InputEvent::Kind::Scroll:
        target = dispatch_scroll(event, tree, seat);
        break;
    case InputEvent::Kind::FocusGained:
    case InputEvent::Kind::FocusLost:
        // Host-confirmed focus state: validate the scope's target.
        focus.validate(tree);
        break;
    case InputEvent::Kind::Resized:
        // Surface metrics: the host/resize path owns it.
        break;
    }
    tree.end_deferral(); // deferred mutations apply at this boundary
    return target;
}

View* InputRouter::hit_test(ViewTree& tree, const Point& point) {
    View* root = tree.root();
    if (root == nullptr) {
        return nullptr;
    }
    Point local{};
    if (!hit_testable(*root) || !map_into_child(*root, point, local) ||
        !local_contains(*root, local)) {
        return nullptr;
    }
    // Deepest, topmost (last painted) descendant under the point.
    View* current = root;
    Point current_local = local;
    View* next = current;
    while (next != nullptr) {
        current = next;
        next = nullptr;
        if (Container* container = dynamic_cast<Container*>(current)) {
            for (auto it = container->children().rbegin();
                 it != container->children().rend(); ++it) {
                View* child = it->get();
                if (child == nullptr || !hit_testable(*child)) {
                    continue;
                }
                Point child_local{};
                if (map_into_child(*child, current_local, child_local) &&
                    local_contains(*child, child_local)) {
                    next = child;
                    current_local = child_local;
                    break;
                }
            }
        }
    }
    return current;
}

void InputRouter::update_hover(ViewTree& tree, SeatState& seat,
                               View* target, const InputEvent& original) {
    const ViewId new_hover = target != nullptr ? target->id() : ViewId{};
    if (new_hover == seat.hover) {
        return;
    }
    // Deliver the derived leave/enter pair to the changed targets
    // (ARCHITECTURE.txt section 6.1): leave to the old target and its
    // bubble chain, enter to the new one.
    if (seat.hover.is_valid()) {
        if (View* left = tree.find(seat.hover)) {
            InputEvent leave = original;
            leave.kind = InputEvent::Kind::PointerLeave;
            dispatch_direct(*left, leave, EventContext::Phase::Target);
            for (View* ancestor : ancestors_of(*left)) {
                dispatch_direct(*ancestor, leave,
                                EventContext::Phase::Bubble);
            }
        }
    }
    seat.hover = new_hover;
    if (new_hover.is_valid() && tree.find(new_hover) != nullptr) {
        InputEvent enter = original;
        enter.kind = InputEvent::Kind::PointerEnter;
        dispatch_direct(*tree.find(new_hover), enter,
                       EventContext::Phase::Target);
    }
}

void InputRouter::dispatch_direct(View& view, const InputEvent& event,
                                  EventContext::Phase phase) {
    Point local{};
    if (!map_to_view_local(view, event.position, local)) {
        local = Point{};
    }
    EventContext context(view.id(), phase, local);
    (void)view.on_event(event, context);
}

View* InputRouter::dispatch_pointer(const InputEvent& event, ViewTree& tree,
                                    FocusScope& focus, SeatState& seat) {
    seat.last_position = event.position;

    View* target = nullptr;
    if (seat.capture.is_valid()) {
        // The capture target receives all motion until release/cancel;
        // a stale capture (removed view) drops to a plain hit test.
        target = tree.find(seat.capture);
    }
    if (target == nullptr &&
        (event.kind == InputEvent::Kind::PointerEnter ||
         event.kind == InputEvent::Kind::PointerMove ||
         event.kind == InputEvent::Kind::PointerPress)) {
        target = hit_test(tree, event.position);
    }
    if (target == nullptr &&
        (event.kind == InputEvent::Kind::PointerRelease ||
         event.kind == InputEvent::Kind::PointerCancel)) {
        target = hit_test(tree, event.position);
    }

    if (event.kind == InputEvent::Kind::PointerPress &&
        target != nullptr) {
        seat.capture = target->id();
    }
    if (event.kind == InputEvent::Kind::PointerRelease ||
        event.kind == InputEvent::Kind::PointerCancel) {
        seat.capture = ViewId{};
    }

    if (target == nullptr) {
        if (event.kind == InputEvent::Kind::PointerMove) {
            update_hover(tree, seat, nullptr, event);
        }
        return nullptr;
    }

    // Propagation: capture ancestors -> target -> bubble
    // (ARCHITECTURE.txt section 6.1).
    Point local{};
    if (!map_to_view_local(*target, event.position, local)) {
        local = Point{};
    }
    const std::vector<View*> chain = ancestors_of(*target);
    for (View* ancestor : chain) {
        EventContext context(target->id(), EventContext::Phase::Capture,
                              local);
        if (ancestor->on_event(event, context) == EventResult::Handled) {
            update_hover(tree, seat, target, event);
            return target;
        }
    }
    EventContext context(target->id(), EventContext::Phase::Target, local);
    const EventResult result = target->on_event(event, context);
    if (context.focus_requested()) {
        (void)focus.set_focus(tree, target->id());
    }
    if (result == EventResult::Handled) {
        update_hover(tree, seat, target, event);
        return target;
    }
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        EventContext bubble(target->id(), EventContext::Phase::Bubble,
                            local);
        if ((*it)->on_event(event, bubble) == EventResult::Handled) {
            update_hover(tree, seat, target, event);
            return target;
        }
    }
    update_hover(tree, seat, target, event);
    return target;
}

View* InputRouter::dispatch_key(const InputEvent& event, ViewTree& tree,
                                FocusScope& focus) {
    View* focused = focus.focused_id().is_valid()
                        ? tree.find(focus.focused_id())
                        : nullptr;
    if (focused == nullptr) {
        if (event.kind == InputEvent::Kind::KeyDown &&
            event.physical_key == PhysicalKey::Tab) {
            (void)(event.modifiers.shift ? focus.focus_previous(tree)
                                         : focus.focus_next(tree));
        }
        return nullptr;
    }
    // Tab/Shift-Tab traverse focus when the focused view does not consume
    // the key (a later text field consumes its own tab handling).
    if (event.kind == InputEvent::Kind::KeyDown &&
        event.physical_key == PhysicalKey::Tab) {
        EventContext context(focused->id(), EventContext::Phase::Target,
                             Point{});
        if (focused->on_event(event, context) == EventResult::Handled) {
            return focused;
        }
        (void)(event.modifiers.shift ? focus.focus_previous(tree)
                                     : focus.focus_next(tree));
        return focused;
    }
    EventContext context(focused->id(), EventContext::Phase::Target,
                         Point{});
    if (focused->on_event(event, context) == EventResult::Handled) {
        return focused;
    }
    // Unhandled keys bubble to the ancestors (shortcut chain).
    for (View* ancestor : ancestors_of(*focused)) {
        if (ancestor->on_event(event, context) == EventResult::Handled) {
            return focused;
        }
    }
    return focused;
}

View* InputRouter::dispatch_scroll(const InputEvent& event, ViewTree& tree,
                                   SeatState& seat) {
    seat.last_position = event.position;
    View* target = seat.capture.is_valid()
                       ? tree.find(seat.capture)
                       : hit_test(tree, event.position);
    if (target == nullptr) {
        return nullptr;
    }
    Point local{};
    if (!map_to_view_local(*target, event.position, local)) {
        local = Point{};
    }
    EventContext context(target->id(), EventContext::Phase::Target, local);
    (void)target->on_event(event, context);
    return target;
}

void InputRouter::recompute_hover(ViewTree& tree) {
    for (auto& [seat_value, seat] : seats_) {
        (void)seat_value;
        if (!seat.inside) {
            continue;
        }
        InputEvent probe;
        probe.kind = InputEvent::Kind::PointerMove;
        probe.seat = InputSeatId{seat_value};
        probe.position = seat.last_position;
        View* target = hit_test(tree, seat.last_position);
        update_hover(tree, seat, target, probe);
    }
}

} // namespace fluido
