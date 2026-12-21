// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <string>

#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/time.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Identity of one input seat (one keyboard+pointer set) of the host. Seat 0
// is never issued; hosts number their seats from one.
struct InputSeatId {
    std::uint32_t value = 0;

    constexpr bool is_valid() const noexcept { return value != 0; }

    friend constexpr bool operator==(const InputSeatId& a,
                                     const InputSeatId& b) noexcept {
        return a.value == b.value;
    }
    friend constexpr bool operator!=(const InputSeatId& a,
                                     const InputSeatId& b) noexcept {
        return !(a == b);
    }
};

// Pointer buttons of the initial toolkit scope.
enum class PointerButton {
    None,
    Primary,
    Secondary,
    Middle,
    Extra1,
    Extra2,
};

// Physical (layout-independent) keys the toolkit interprets itself; other
// keys pass through with their logical key code point and Unknown here.
enum class PhysicalKey {
    Unknown,
    Escape,
    Tab,
    Return,
    Space,
    Left,
    Right,
    Up,
    Down,
    Home,
    End,
    Backspace,
    Delete,
    LeftShift,
    RightShift,
    LeftControl,
    RightControl,
    LeftAlt,
    RightAlt,
};

// Keyboard modifier state at event time.
struct InputModifiers {
    bool shift = false;
    bool control = false;
    bool alt = false;
    bool meta = false;

    friend constexpr bool operator==(const InputModifiers& a,
                                     const InputModifiers& b) noexcept {
        return a.shift == b.shift && a.control == b.control &&
               a.alt == b.alt && a.meta == b.meta;
    }
    friend constexpr bool operator!=(const InputModifiers& a,
                                     const InputModifiers& b) noexcept {
        return !(a == b);
    }
};

// Units a scroll delta is expressed in.
enum class ScrollUnit {
    // Continuous delta already normalized by the host into logical units.
    Pixels,
    // Discrete wheel notches (positive toward the user).
    Notches,
};

// One typed platform-neutral input event (ARCHITECTURE.txt section 6.1).
// The host normalizes native events into these values: a monotonic
// timestamp, the seat that produced the event and the native serial where
// a compositor operation requires one. The router owns propagation; the
// payload members carry meaning only for the active kind.
class InputEvent {
public:
    enum class Kind {
        // Pointer lifecycle on one surface. Enter/leave are derived by the
        // router from movement; cancel models device removal or a
        // compositor-initiated grab break.
        PointerEnter,
        PointerLeave,
        PointerMove,
        PointerPress,
        PointerRelease,
        PointerCancel,
        // Keys: down, up and repeat of one physical/logical key.
        KeyDown,
        KeyUp,
        KeyRepeat,
        // Scroll of one axis (delta sign: positive y scrolls down).
        Scroll,
        // Focus change of the surface (host-confirmed state, not a request).
        FocusGained,
        FocusLost,
        // Surface scale/extent notification (host-normalized).
        Resized,
    };

    Kind kind = Kind::PointerMove;
    MonotonicTime timestamp{};
    InputSeatId seat{1};
    // Opaque host serial carried for native operations; never fabricated by
    // toolkit code.
    std::uint32_t serial = 0;

    // Pointer payloads (surface-local coordinates, logical units).
    Point position{};
    PointerButton button = PointerButton::None;
    // Keyboard payload.
    PhysicalKey physical_key = PhysicalKey::Unknown;
    // Logical key label (host keymap text): a single code point, or zero.
    std::uint32_t logical_key = 0;
    // The committed text of a completed host compose sequence (dead
    // keys, where the platform keymap composes one): multi-code-point
    // text that is not a single key label. Empty for ordinary keys
    // whose logical_key carries the text.
    std::string committed_text;
    InputModifiers modifiers{};

    // Scroll payload.
    float delta_x = 0.0F;
    float delta_y = 0.0F;
    ScrollUnit scroll_unit = ScrollUnit::Pixels;

    // Resized payload (new logical size).
    Size size{};

    // True when the event carries finite payload values for its kind.
    FLUIDO_API bool is_valid() const noexcept;

    // Short stable label of the kind, for diagnostics and tests.
    FLUIDO_API static const char* kind_label(Kind kind) noexcept;
};

} // namespace fluido
