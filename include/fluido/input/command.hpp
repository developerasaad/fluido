// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>

namespace fluido {

// Typed semantic commands routed through the focus chain
// (ARCHITECTURE.txt section 6.1). Commands are the keyboard/programmatic
// intents a view can act on; raw key events keep their InputEvent form.
enum class CommandId : std::uint16_t {
    // Activate the focused/candidate view (Return/Space on controls).
    Activate,
    // Escape-driven dismissal or cancellation.
    Cancel,
    // Focus traversal intents.
    MoveFocusNext,
    MoveFocusPrevious,
    // Move focus to the first/last eligible view of the scope.
    MoveFocusFirst,
    MoveFocusLast,
    // Selection intents (consumed by controls of later phases).
    SelectNext,
    SelectPrevious,
};

} // namespace fluido
