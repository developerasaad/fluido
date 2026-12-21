// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "seat.hpp"

#include <algorithm>

#include "event_loop.hpp"

#include <xkbcommon/xkbcommon.h>

#include <sys/mman.h>
#include <unistd.h>

#include <wayland-client.h>

#include <cerrno>
#include <cstring>
#include <utility>

#include "display.hpp"

namespace fluido::linux_host {

namespace {

// The cursor names of the initial toolkit vocabulary mapped onto the
// protocol's shape enum (cursor-shape is the native integration;
// no bundled cursor assets, DESIGN.txt section 5.3).
std::uint32_t cursor_shape_of(const char* name) {
    if (std::strcmp(name, "text") == 0) {
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT;
    }
    if (std::strcmp(name, "pointer") == 0) {
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER;
    }
    if (std::strcmp(name, "crosshair") == 0) {
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_CROSSHAIR;
    }
    if (std::strcmp(name, "wait") == 0) {
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_WAIT;
    }
    if (std::strcmp(name, "progress") == 0) {
        return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_PROGRESS;
    }
    return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
}

} // namespace

struct SeatCallbacks {
    static void seat_capabilities(void* data, wl_seat*, std::uint32_t caps) {
        static_cast<WaylandSeat*>(data)->handle_capabilities(caps);
    }

    static void seat_name(void*, wl_seat*, const char*) {
        // The seat name is informational; the toolkit identifies seats by
        // index.
    }

    static void pointer_enter(void* data, wl_pointer*, std::uint32_t serial,
                              wl_surface* surface, wl_fixed_t x,
                              wl_fixed_t y) {
        auto* seat = static_cast<WaylandSeat*>(data);
        seat->last_serial_ = serial;
        seat->pointer_surface_ = surface;
        seat->pointer_x_ = wl_fixed_to_double(x);
        seat->pointer_y_ = wl_fixed_to_double(y);
        InputEvent event;
        event.kind = InputEvent::Kind::PointerEnter;
        event.seat = seat->toolkit_seat_;
        event.serial = serial;
        event.position = Point{seat->pointer_x_, seat->pointer_y_};
        seat->events_->dispatch_input(surface, event);
    }

    static void pointer_leave(void* data, wl_pointer*, std::uint32_t serial,
                              wl_surface* surface) {
        auto* seat = static_cast<WaylandSeat*>(data);
        seat->last_serial_ = serial;
        if (seat->pointer_surface_ == surface) {
            seat->pointer_surface_ = nullptr;
        }
        InputEvent event;
        event.kind = InputEvent::Kind::PointerLeave;
        event.seat = seat->toolkit_seat_;
        event.serial = serial;
        event.position = Point{seat->pointer_x_, seat->pointer_y_};
        seat->events_->dispatch_input(surface, event);
    }

    static void pointer_motion(void* data, wl_pointer*, std::uint32_t time,
                               wl_fixed_t x, wl_fixed_t y) {
        auto* seat = static_cast<WaylandSeat*>(data);
        seat->pointer_x_ = wl_fixed_to_double(x);
        seat->pointer_y_ = wl_fixed_to_double(y);
        InputEvent event;
        event.kind = InputEvent::Kind::PointerMove;
        event.seat = seat->toolkit_seat_;
        event.position = Point{seat->pointer_x_, seat->pointer_y_};
        // Wayland timestamps are milliseconds; the monotonic clock of the
        // host provides the framework timestamp.
        (void)time;
        seat->events_->dispatch_input(seat->pointer_surface_, event);
    }

    static void pointer_button(void* data, wl_pointer*, std::uint32_t serial,
                               std::uint32_t, std::uint32_t button,
                               std::uint32_t state) {
        auto* seat = static_cast<WaylandSeat*>(data);
        seat->last_serial_ = serial;
        InputEvent event;
        event.kind = state == WL_POINTER_BUTTON_STATE_PRESSED
                         ? InputEvent::Kind::PointerPress
                         : InputEvent::Kind::PointerRelease;
        event.seat = seat->toolkit_seat_;
        event.serial = serial;
        event.position = Point{seat->pointer_x_, seat->pointer_y_};
        switch (button) {
        case 0x110: // BTN_LEFT
            event.button = PointerButton::Primary;
            break;
        case 0x111: // BTN_RIGHT
            event.button = PointerButton::Secondary;
            break;
        case 0x112: // BTN_MIDDLE
            event.button = PointerButton::Middle;
            break;
        case 0x113:
            event.button = PointerButton::Extra1;
            break;
        case 0x114:
            event.button = PointerButton::Extra2;
            break;
        default:
            event.button = PointerButton::None;
            break;
        }
        if (state == WL_POINTER_BUTTON_STATE_PRESSED &&
            event.button != PointerButton::None) {
            seat->press_serial_ = serial;
        }
        seat->events_->dispatch_input(seat->pointer_surface_, event);
    }

    static void pointer_axis(void* data, wl_pointer*, std::uint32_t time,
                             std::uint32_t axis, wl_fixed_t value) {
        auto* seat = static_cast<WaylandSeat*>(data);
        (void)time;
        // Accumulate within the pointer frame; the frame event flushes
        // one typed Scroll.
        const float delta = wl_fixed_to_double(value);
        if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
            seat->scroll_y_ += delta;
        } else {
            seat->scroll_x_ += delta;
        }
    }

    static void pointer_axis_discrete(void*, wl_pointer*,
                                      std::uint32_t axis,
                                      std::int32_t discrete) {
        (void)axis;
        (void)discrete;
        // The value120 accumulation covers the same information; the
        // discrete event needs no separate handling here.
    }

    static void pointer_axis_value120(void* data, wl_pointer*,
                                      std::uint32_t axis,
                                      std::int32_t value120) {
        auto* seat = static_cast<WaylandSeat*>(data);
        // value120 encodes notches in 1/120 units: one notch is +/-120.
        if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
            seat->scroll_y_ += static_cast<float>(value120) / 120.0F;
        } else {
            seat->scroll_x_ += static_cast<float>(value120) / 120.0F;
        }
        seat->scroll_is_notches_ = true;
    }

    static void pointer_frame(void* data, wl_pointer*) {
        auto* seat = static_cast<WaylandSeat*>(data);
        if (seat->scroll_x_ == 0.0F && seat->scroll_y_ == 0.0F) {
            return;
        }
        InputEvent event;
        event.kind = InputEvent::Kind::Scroll;
        event.seat = seat->toolkit_seat_;
        event.position = Point{seat->pointer_x_, seat->pointer_y_};
        if (seat->scroll_is_notches_) {
            // Wheel notches toward the user are positive: the toolkit's
            // convention keeps positive y scrolling down.
            event.scroll_unit = ScrollUnit::Notches;
            event.delta_x = seat->scroll_x_;
            event.delta_y = seat->scroll_y_;
        } else {
            // Continuous (trackpad) axes arrive in surface-local logical
            // units already.
            event.scroll_unit = ScrollUnit::Pixels;
            event.delta_x = seat->scroll_x_;
            event.delta_y = seat->scroll_y_;
        }
        seat->scroll_x_ = 0.0F;
        seat->scroll_y_ = 0.0F;
        seat->scroll_is_notches_ = false;
        seat->events_->dispatch_input(seat->pointer_surface_, event);
    }

    static void pointer_axis_source(void*, wl_pointer*, std::uint32_t) {
        // The source (wheel/finger/continuous) is recorded nowhere: the
        // units of the accumulated values drive the typed event.
    }

    static void pointer_axis_stop(void*, wl_pointer*, std::uint32_t,
                                  std::uint32_t) {
        // The stop marks the end of a continuous gesture; the frame
        // flush carries the semantics this phase needs.
    }

    static void keyboard_keymap(void* data, wl_keyboard*,
                               std::uint32_t format, std::int32_t fd,
                               std::uint32_t size) {
        auto* seat = static_cast<WaylandSeat*>(data);
        if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) {
            // The compositor's keymap string arrives as a private copy:
            // mmap it read-only, build the xkb state, then unmap (xkb
            // compiles its own copy).
            void* mapping = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
            if (mapping != MAP_FAILED) {
                const char* text = static_cast<const char*>(mapping);
                (void)seat->keyboard_state_.load_keymap(text);
                munmap(mapping, size);
            }
        } else {
            (void)seat->keyboard_state_.load_keymap(nullptr);
        }
        ::close(fd); // the compositor sends a private copy: always ours
    }

    static void keyboard_enter(void* data, wl_keyboard*, std::uint32_t serial,
                               wl_surface* surface, wl_array*) {
        auto* seat = static_cast<WaylandSeat*>(data);
        seat->last_serial_ = serial;
        seat->keyboard_surface_ = surface;
        InputEvent event;
        event.kind = InputEvent::Kind::FocusGained;
        event.seat = seat->toolkit_seat_;
        event.serial = serial;
        seat->events_->dispatch_input(surface, event);
        seat->events_->keyboard_focus(surface, true);
    }

    static void keyboard_leave(void* data, wl_keyboard*, std::uint32_t serial,
                               wl_surface* surface) {
        auto* seat = static_cast<WaylandSeat*>(data);
        seat->last_serial_ = serial;
        if (seat->keyboard_surface_ == surface) {
            seat->keyboard_surface_ = nullptr;
        }
        InputEvent event;
        event.kind = InputEvent::Kind::FocusLost;
        event.seat = seat->toolkit_seat_;
        event.serial = serial;
        seat->events_->dispatch_input(surface, event);
        seat->events_->keyboard_focus(surface, false);
        // A key still repeating on the lost surface stops here
        // (IMPLEMENTATION.txt section 12.2).
        seat->repeating_ = false;
        seat->repeat_key_ = 0;
    }

    static void keyboard_key(void* data, wl_keyboard*, std::uint32_t serial,
                            std::uint32_t time, std::uint32_t key,
                            std::uint32_t state) {
        auto* seat = static_cast<WaylandSeat*>(data);
        seat->last_serial_ = serial;
        const bool pressed = state == WL_KEYBOARD_KEY_STATE_PRESSED;
        const KeyboardState::Resolved resolved =
            seat->keyboard_state_.resolve_key(key, pressed);

        InputEvent event;
        event.kind = pressed ? InputEvent::Kind::KeyDown
                             : InputEvent::Kind::KeyUp;
        event.seat = seat->toolkit_seat_;
        event.serial = serial;
        event.timestamp = monotonic_now();
        event.physical_key = resolved.physical;
        event.logical_key = resolved.logical_key;
        // The composed text of a completed dead-key sequence is the
        // event's committed payload (a release or an ordinary key
        // carries none; the logical_key carries the ordinary text).
        event.committed_text = std::move(resolved.committed_text);
        event.modifiers = resolved.modifiers;
        seat->events_->dispatch_input(seat->keyboard_surface_, event);

        if (pressed) {
            if (seat->keyboard_state_.key_repeats(key) &&
                seat->repeat_interval_ms_ > 0) {
                seat->repeating_ = true;
                seat->repeat_key_ = key;
                seat->repeat_next_ =
                    monotonic_now() + Duration::from_milliseconds(
                                          seat->repeat_delay_ms_);
            } else {
                seat->repeating_ = false;
                seat->repeat_key_ = 0;
            }
        } else if (seat->repeat_key_ == key) {
            seat->repeating_ = false;
            seat->repeat_key_ = 0;
        }
        (void)time;
    }

    static void keyboard_modifiers(void* data, wl_keyboard*,
                                  std::uint32_t serial,
                                  std::uint32_t depressed,
                                  std::uint32_t latched,
                                  std::uint32_t locked,
                                  std::uint32_t group) {
        auto* seat = static_cast<WaylandSeat*>(data);
        seat->last_serial_ = serial;
        xkb_state* state = seat->keyboard_state_.raw_state();
        if (state != nullptr) {
            // The layout group applies as the locked layout index; the
            // base/latched group components the protocol does not carry
            // stay zero.
            xkb_state_update_mask(state, depressed, latched, locked, 0, 0,
                                 group);
        }
    }

    static void keyboard_repeat_info(void* data, wl_keyboard*,
                                     std::int32_t rate,
                                     std::int32_t delay) {
        // The compositor's repeat policy applies to the keys this client
        // repeats locally (the protocol sends the compositor's own
        // settings; a zero rate disables repeating).
        auto* seat = static_cast<WaylandSeat*>(data);
        if (delay > 0) {
            seat->repeat_delay_ms_ = delay;
        }
        if (rate > 0) {
            seat->repeat_interval_ms_ = std::max<std::int32_t>(1, 1000 / rate);
        } else {
            seat->repeat_interval_ms_ = 0;
            seat->repeating_ = false;
            seat->repeat_key_ = 0;
        }
    }
};

} // namespace fluido::linux_host

namespace {

constexpr wl_seat_listener kSeatListener{
    &fluido::linux_host::SeatCallbacks::seat_capabilities,
    &fluido::linux_host::SeatCallbacks::seat_name};
constexpr wl_pointer_listener kPointerListener{
    &fluido::linux_host::SeatCallbacks::pointer_enter,
    &fluido::linux_host::SeatCallbacks::pointer_leave,
    &fluido::linux_host::SeatCallbacks::pointer_motion,
    &fluido::linux_host::SeatCallbacks::pointer_button,
    &fluido::linux_host::SeatCallbacks::pointer_axis,
    &fluido::linux_host::SeatCallbacks::pointer_frame,
    &fluido::linux_host::SeatCallbacks::pointer_axis_source,
    &fluido::linux_host::SeatCallbacks::pointer_axis_stop,
    &fluido::linux_host::SeatCallbacks::pointer_axis_discrete,
    &fluido::linux_host::SeatCallbacks::pointer_axis_value120,
    nullptr, // axis_relative_direction: v9 event, not used in this phase
};
constexpr wl_keyboard_listener kKeyboardListener{
    &fluido::linux_host::SeatCallbacks::keyboard_keymap,
    &fluido::linux_host::SeatCallbacks::keyboard_enter,
    &fluido::linux_host::SeatCallbacks::keyboard_leave,
    &fluido::linux_host::SeatCallbacks::keyboard_key,
    &fluido::linux_host::SeatCallbacks::keyboard_modifiers,
    &fluido::linux_host::SeatCallbacks::keyboard_repeat_info};

} // namespace

namespace fluido::linux_host {

WaylandSeat::WaylandSeat(WaylandSeat&& other) noexcept
    : display_(other.display_),
      seat_(other.seat_),
      pointer_(other.pointer_),
      keyboard_(other.keyboard_),
      events_(other.events_),
      keyboard_state_(std::move(other.keyboard_state_)),
      seat_index_(other.seat_index_),
      toolkit_seat_(other.toolkit_seat_),
      pointer_surface_(other.pointer_surface_),
      pointer_x_(other.pointer_x_),
      pointer_y_(other.pointer_y_),
      keyboard_surface_(other.keyboard_surface_),
      last_serial_(other.last_serial_),
      press_serial_(other.press_serial_),
      repeat_key_(other.repeat_key_),
      repeat_next_(other.repeat_next_),
      repeating_(other.repeating_) {
    other.seat_ = nullptr;
    other.pointer_ = nullptr;
    other.keyboard_ = nullptr;
    other.pointer_surface_ = nullptr;
    other.keyboard_surface_ = nullptr;
    other.repeating_ = false;
}

WaylandSeat& WaylandSeat::operator=(WaylandSeat&& other) noexcept {
    if (this != &other) {
        this->~WaylandSeat();
        new (this) WaylandSeat(std::move(other));
    }
    return *this;
}

WaylandSeat::~WaylandSeat() {
    // The wl_seat global belongs to the display (its teardown destroys
    // it); this adapter releases only the objects it created.
    release_seat_objects();
}

void WaylandSeat::release_seat_objects() {
    if (pointer_ != nullptr) {
        wl_pointer_release(pointer_);
        pointer_ = nullptr;
    }
    if (keyboard_ != nullptr) {
        wl_keyboard_release(keyboard_);
        keyboard_ = nullptr;
    }
}

Result<void> WaylandSeat::attach(WaylandDisplay* display, wl_seat* seat,
                                 std::uint32_t toolkit_seat_index,
                                 SeatEvents* events) {
    if (display == nullptr || seat == nullptr || events == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "WaylandSeat::attach: the display, seat and event sink must "
            "be present"));
    }
    display_ = display;
    seat_ = seat;
    events_ = events;
    seat_index_ = toolkit_seat_index;
    toolkit_seat_ = InputSeatId{toolkit_seat_index};
    wl_seat_add_listener(seat_, &kSeatListener, this);
    return {};
}

void WaylandSeat::handle_capabilities(std::uint32_t capabilities) {
    const bool wants_pointer =
        (capabilities & WL_SEAT_CAPABILITY_POINTER) != 0;
    const bool wants_keyboard =
        (capabilities & WL_SEAT_CAPABILITY_KEYBOARD) != 0;
    if (wants_pointer && pointer_ == nullptr) {
        pointer_ = wl_seat_get_pointer(seat_);
        if (pointer_ != nullptr) {
            wl_pointer_add_listener(pointer_, &kPointerListener, this);
        }
    } else if (!wants_pointer && pointer_ != nullptr) {
        wl_pointer_release(pointer_);
        pointer_ = nullptr;
        // The pointer went away: the hover of the previous surface ends.
        if (pointer_surface_ != nullptr) {
            InputEvent event;
            event.kind = InputEvent::Kind::PointerCancel;
            event.seat = toolkit_seat_;
            events_->dispatch_input(pointer_surface_, event);
            pointer_surface_ = nullptr;
        }
    }
    if (wants_keyboard && keyboard_ == nullptr) {
        keyboard_ = wl_seat_get_keyboard(seat_);
        if (keyboard_ != nullptr) {
            wl_keyboard_add_listener(keyboard_, &kKeyboardListener, this);
        }
    } else if (!wants_keyboard && keyboard_ != nullptr) {
        wl_keyboard_release(keyboard_);
        keyboard_ = nullptr;
        if (keyboard_surface_ != nullptr) {
            InputEvent event;
            event.kind = InputEvent::Kind::FocusLost;
            event.seat = toolkit_seat_;
            events_->dispatch_input(keyboard_surface_, event);
            events_->keyboard_focus(keyboard_surface_, false);
            keyboard_surface_ = nullptr;
        }
        repeating_ = false;
        repeat_key_ = 0;
    }
}

std::optional<MonotonicTime> WaylandSeat::repeat_deadline() const
    noexcept {
    if (!repeating_ || keyboard_surface_ == nullptr ||
        repeat_interval_ms_ <= 0) {
        return std::nullopt;
    }
    return repeat_next_;
}

void WaylandSeat::pump_repeats(MonotonicTime now) {
    if (!repeating_ || keyboard_surface_ == nullptr ||
        repeat_interval_ms_ <= 0) {
        repeating_ = false;
        repeat_key_ = 0;
        return;
    }
    if (repeat_next_ > now) {
        return;
    }
    // The repeat payload resolves once at the current state (a repeat is
    // not a fresh press: the compose table is not re-fed).
    const KeyboardState::Resolved resolved =
        keyboard_state_.repeat_payload(repeat_key_);
    // Bounded catch-up: at most a small backlog of repeats per pump, so
    // a long-blocked loop coalesces instead of bursting.
    constexpr int kMaxCatchup = 4;
    int fired = 0;
    while (repeat_next_ <= now && fired < kMaxCatchup) {
        InputEvent event;
        event.kind = InputEvent::Kind::KeyRepeat;
        event.seat = toolkit_seat_;
        event.serial = last_serial_;
        event.timestamp = repeat_next_;
        event.physical_key = resolved.physical;
        event.logical_key = resolved.logical_key;
        event.modifiers = resolved.modifiers;
        events_->dispatch_input(keyboard_surface_, event);
        repeat_next_ =
            repeat_next_ + Duration::from_milliseconds(repeat_interval_ms_);
        ++fired;
    }
    if (repeat_next_ <= now) {
        // The remaining backlog coalesces to one interval from now.
        repeat_next_ = now + Duration::from_milliseconds(repeat_interval_ms_);
    }
}

void WaylandSeat::set_cursor_shape(const char* shape_name) {
    // The cursor-shape protocol replaces cursor-theme surfaces; when the
    // compositor does not advertise it the default cursor stays
    // (no bundled assets, DESIGN.txt section 5.3).
    if (display_ == nullptr || display_->cursor_shape_manager() == nullptr ||
        pointer_ == nullptr) {
        return;
    }
    wp_cursor_shape_device_v1* device =
        wp_cursor_shape_manager_v1_get_pointer(
            display_->cursor_shape_manager(), pointer_);
    if (device == nullptr) {
        return;
    }
    wp_cursor_shape_device_v1_set_shape(device, last_serial_,
                                        cursor_shape_of(shape_name));
    wp_cursor_shape_device_v1_destroy(device);
}

} // namespace fluido::linux_host
