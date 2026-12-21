// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the xkbcommon state of one seat's
// keyboard (ARCHITECTURE.txt section 9.2). Owns the keymap delivered by
// the compositor (the mmapped fd), the modifier state, the compose table
// for dead-key sequences and the repeat policy of the toolkit's own
// repeat timer.

#include <cstdint>
#include <optional>
#include <string>

#include <fluido/input/event.hpp>

struct xkb_context;
struct xkb_keymap;
struct xkb_state;
struct xkb_compose_table;
struct xkb_compose_state;

namespace fluido::linux_host {

class KeyboardState {
public:
    KeyboardState() = default;
    KeyboardState(KeyboardState&&) noexcept;
    KeyboardState& operator=(KeyboardState&&) noexcept;
    ~KeyboardState();

    // Adopts the compositor's keymap string (the borrowed mmapped buffer
    // of the fd; the caller keeps the mapping) and builds the state.
    [[nodiscard]] Result<void> load_keymap(const char* keymap_string);

    bool valid() const noexcept { return state_ != nullptr; }

    // Resolves one Linux evdev keycode into the toolkit's key payload:
    // the physical key the framework interprets, the logical code point
    // (zero when none), the composed text of a completed dead-key
    // sequence, and the modifier set.
    struct Resolved {
        PhysicalKey physical = PhysicalKey::Unknown;
        std::uint32_t logical_key = 0;
        std::string committed_text; // composed text (dead keys), else ""
        InputModifiers modifiers{};
    };
    [[nodiscard]] Resolved resolve_key(std::uint32_t evdev_code,
                                       bool pressed);

    // The payload of one repeating key (the host's repeat timer): the
    // current physical key, code point and modifiers of the held key,
    // without feeding the compose state or mutating anything (a repeat
    // is not a fresh press).
    [[nodiscard]] Resolved repeat_payload(std::uint32_t evdev_code) const;

    // The repeat policy of the keys the compositor marks repeating.
    struct RepeatPolicy {
        std::int32_t delay_ms = 500;
        std::int32_t interval_ms = 33;
    };
    static constexpr RepeatPolicy repeat_policy() noexcept {
        return RepeatPolicy{};
    }
    bool key_repeats(std::uint32_t evdev_code) const;

    InputModifiers modifiers() const;

    // The raw state of the compositor's modifiers event (xkb_state_update_mask
    // is the documented update path); null before a keymap arrived.
    xkb_state* raw_state() const noexcept { return state_; }

private:
    void update_modifiers();
    xkb_context* context_ = nullptr;
    xkb_keymap* keymap_ = nullptr;
    xkb_state* state_ = nullptr;
    xkb_compose_table* compose_table_ = nullptr;
    xkb_compose_state* compose_state_ = nullptr;
};

// Maps one xkb keysym to the toolkit's physical key vocabulary; exposed
// for the unit test of the mapping.
PhysicalKey physical_key_of_keysym(std::uint32_t keysym) noexcept;

} // namespace fluido::linux_host
