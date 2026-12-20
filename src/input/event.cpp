// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <cmath>

#include <fluido/input/event.hpp>

namespace fluido {

namespace {

bool payload_finite(const InputEvent& event) noexcept {
    switch (event.kind) {
    case InputEvent::Kind::PointerEnter:
    case InputEvent::Kind::PointerLeave:
    case InputEvent::Kind::PointerMove:
    case InputEvent::Kind::PointerPress:
    case InputEvent::Kind::PointerRelease:
    case InputEvent::Kind::PointerCancel:
        return event.position.is_finite();
    case InputEvent::Kind::KeyDown:
    case InputEvent::Kind::KeyUp:
    case InputEvent::Kind::KeyRepeat:
    case InputEvent::Kind::FocusGained:
    case InputEvent::Kind::FocusLost:
        return true;
    case InputEvent::Kind::Scroll:
        return std::isfinite(event.delta_x) && std::isfinite(event.delta_y);
    case InputEvent::Kind::Resized:
        return event.size.is_valid();
    }
    return false;
}

} // namespace

bool InputEvent::is_valid() const noexcept {
    if (!seat.is_valid()) {
        return false;
    }
    return payload_finite(*this);
}

const char* InputEvent::kind_label(Kind kind) noexcept {
    switch (kind) {
    case Kind::PointerEnter: return "PointerEnter";
    case Kind::PointerLeave: return "PointerLeave";
    case Kind::PointerMove: return "PointerMove";
    case Kind::PointerPress: return "PointerPress";
    case Kind::PointerRelease: return "PointerRelease";
    case Kind::PointerCancel: return "PointerCancel";
    case Kind::KeyDown: return "KeyDown";
    case Kind::KeyUp: return "KeyUp";
    case Kind::KeyRepeat: return "KeyRepeat";
    case Kind::Scroll: return "Scroll";
    case Kind::FocusGained: return "FocusGained";
    case Kind::FocusLost: return "FocusLost";
    case Kind::Resized: return "Resized";
    }
    return "Unknown";
}

} // namespace fluido
