// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: one wl_seat of the connection
// (ARCHITECTURE.txt section 9.2). The seat owns the pointer and keyboard
// objects of its negotiated capabilities, tracks the serials of the
// events (grab/data operations consume them; none are fabricated), drives
// the xkb keyboard state, keeps its own repeat timer and converts every
// event into the toolkit's typed InputEvent through the window lookup of
// the host. Multiple seats each hold independent state; the framework's
// InputSeatId is the seat's index in the display enumeration.

#include <cstdint>
#include <functional>
#include <optional>

#include <fluido/foundation/time.hpp>
#include <fluido/input/event.hpp>

#include <wayland-client.h>

#include "keyboard.hpp"

namespace fluido::linux_host {

class WaylandDisplay;

// The interface the seat reports through (implemented by the
// application's host glue).
class SeatEvents {
public:
    virtual ~SeatEvents() = default;

    // One converted event for a known window; a null surface means the
    // event has no Fluido target (another client's window).
    virtual void dispatch_input(wl_surface* surface,
                                const InputEvent& event) = 0;
    // Keyboard focus moved to a window of this process (or none).
    virtual void keyboard_focus(wl_surface* surface, bool focused) = 0;
};

class WaylandSeat {
public:
    WaylandSeat() = default;
    WaylandSeat(WaylandSeat&&) noexcept;
    WaylandSeat& operator=(WaylandSeat&&) noexcept;
    ~WaylandSeat();

    // Binds the seat objects (the display allocated the wl_seat global).
    [[nodiscard]] Result<void> attach(WaylandDisplay* display,
                                      wl_seat* seat,
                                      std::uint32_t toolkit_seat_index,
                                      SeatEvents* events);

    wl_seat* seat() const noexcept { return seat_; }
    std::uint32_t toolkit_seat_index() const noexcept { return seat_index_; }

    // The most recent serial of a pointer press (popup grabs, drags and
    // move/resize consume it); zero before any interaction.
    std::uint32_t last_press_serial() const noexcept {
        return press_serial_;
    }
    std::uint32_t last_serial() const noexcept { return last_serial_; }

    // True while the pointer is over one of our surfaces.
    bool pointer_over_ours() const noexcept { return pointer_surface_ != nullptr; }

    // The keyboard state of this seat (the xkb adapter).
    KeyboardState& keyboard() noexcept { return keyboard_state_; }

    void set_cursor_shape(const char* shape_name);
    bool has_keyboard() const noexcept { return keyboard_ != nullptr; }
    bool has_pointer() const noexcept { return pointer_ != nullptr; }

    // The host's repeat pump (the application loop drives it): the next
    // due repeat deadline for the poll timeout (absent when no key of
    // the focused surface repeats), and the firing of due repeats as
    // KeyRepeat events under the compositor's own repeat policy
    // (bounded catch-up: one per interval with a small cap so a blocked
    // loop cannot dump an unbounded burst).
    [[nodiscard]] std::optional<MonotonicTime> repeat_deadline() const
        noexcept;
    void pump_repeats(MonotonicTime now);

private:
    friend struct SeatCallbacks;
    void handle_capabilities(std::uint32_t capabilities);
    void release_seat_objects();

    WaylandDisplay* display_ = nullptr;
    wl_seat* seat_ = nullptr;
    wl_pointer* pointer_ = nullptr;
    wl_keyboard* keyboard_ = nullptr;
    SeatEvents* events_ = nullptr;
    KeyboardState keyboard_state_;
    std::uint32_t seat_index_ = 0;
    InputSeatId toolkit_seat_{};

    // Pointer state: the current surface, position (surface-local logical)
    // and the pressed buttons.
    wl_surface* pointer_surface_ = nullptr;
    float pointer_x_ = 0.0F;
    float pointer_y_ = 0.0F;
    // Keyboard focus surface of this seat.
    wl_surface* keyboard_surface_ = nullptr;

    std::uint32_t last_serial_ = 0;
    std::uint32_t press_serial_ = 0;
    // Scroll accumulation of the pointer frame (value120 and continuous
    // deltas compose one Scroll event per frame).
    float scroll_x_ = 0.0F;
    float scroll_y_ = 0.0F;
    bool scroll_is_notches_ = false;
    // Key repeat state (the compositor's repeat-info policy applies).
    std::uint32_t repeat_key_ = 0;
    MonotonicTime repeat_next_{};
    bool repeating_ = false;
    std::int32_t repeat_delay_ms_ = 500;
    std::int32_t repeat_interval_ms_ = 33;

    // The keymap fd mapping of the current keyboard.
    void* keymap_mapping_ = nullptr;
    std::size_t keymap_size_ = 0;
};

} // namespace fluido::linux_host
