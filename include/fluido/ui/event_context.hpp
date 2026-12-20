// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>

#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/input/command.hpp>
#include <fluido/input/event.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

class View;

// The result of one view's event handling: an unhandled event continues
// propagation; a handled event stops at the toolkit's discretion.
enum class EventResult : std::uint8_t {
    Unhandled,
    Handled,
};

// Dispatch context of one event (ARCHITECTURE.txt section 5.4): the
// checked target/phase, the handled state, focus and capture requests,
// and the deferred-mutation channel. The router owns propagation; views
// request tree changes through this context, never execute them.
class EventContext {
public:
    enum class Phase : std::uint8_t {
        Capture, // tunneling from the root toward the target
        Target,  // the hit target itself
        Bubble,  // back toward the root
    };

    EventContext() = default;

    // The event's target (checked by the router before dispatch; a view
    // removed mid-dispatch receives nothing).
    ViewId target() const noexcept { return target_; }
    Phase phase() const noexcept { return phase_; }

    bool handled() const noexcept { return handled_; }
    void mark_handled() noexcept { handled_ = true; }

    // Focus/capture requests honored at the router's safe boundary.
    void request_focus() noexcept { focus_requested_ = true; }
    void request_capture() noexcept { capture_requested_ = true; }
    // A typed command the view asks the router to route (e.g. focus
    // traversal) after the event completes.
    void request_command(CommandId command) noexcept {
        requested_command_ = command;
    }
    bool focus_requested() const noexcept { return focus_requested_; }
    bool capture_requested() const noexcept { return capture_requested_; }
    CommandId requested_command() const noexcept { return requested_command_; }

    // The event's surface-local position mapped into this view's local
    // space (the router computed it with the committed presentation).
    Point local_position() const noexcept { return local_position_; }

private:
    friend class InputRouter;
    EventContext(ViewId target, Phase phase, Point local_position) noexcept
        : target_(target),
          phase_(phase),
          local_position_(local_position) {}

    ViewId target_{};
    Phase phase_ = Phase::Target;
    Point local_position_{};
    bool handled_ = false;
    bool focus_requested_ = false;
    bool capture_requested_ = false;
    CommandId requested_command_ = CommandId::Activate;
};

} // namespace fluido
