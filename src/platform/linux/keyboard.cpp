// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "keyboard.hpp"

#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>

#include <cstdlib>
#include <cstring>
#include <utility>

namespace fluido::linux_host {

namespace {

PhysicalKey map_keysym(std::uint32_t keysym) noexcept {
    switch (keysym) {
    case XKB_KEY_Escape:
        return PhysicalKey::Escape;
    case XKB_KEY_Tab:
        return PhysicalKey::Tab;
    case XKB_KEY_Return:
        return PhysicalKey::Return;
    case XKB_KEY_space:
        return PhysicalKey::Space;
    case XKB_KEY_Left:
        return PhysicalKey::Left;
    case XKB_KEY_Right:
        return PhysicalKey::Right;
    case XKB_KEY_Up:
        return PhysicalKey::Up;
    case XKB_KEY_Down:
        return PhysicalKey::Down;
    case XKB_KEY_Home:
        return PhysicalKey::Home;
    case XKB_KEY_End:
        return PhysicalKey::End;
    case XKB_KEY_BackSpace:
        return PhysicalKey::Backspace;
    case XKB_KEY_Delete:
        return PhysicalKey::Delete;
    case XKB_KEY_Shift_L:
        return PhysicalKey::LeftShift;
    case XKB_KEY_Shift_R:
        return PhysicalKey::RightShift;
    case XKB_KEY_Control_L:
        return PhysicalKey::LeftControl;
    case XKB_KEY_Control_R:
        return PhysicalKey::RightControl;
    case XKB_KEY_Alt_L:
        return PhysicalKey::LeftAlt;
    case XKB_KEY_Alt_R:
        return PhysicalKey::RightAlt;
    default:
        return PhysicalKey::Unknown;
    }
}

// Decodes the first UTF-8 code point of a bounded buffer (the shared
// translation of a key's text into the logical key value; multi-code-
// point payloads are not a single key label).
std::uint32_t decode_first_code_point(const unsigned char* raw,
                                       std::size_t length) {
    if (length == 0 || raw == nullptr) {
        return 0;
    }
    std::uint32_t code = 0;
    std::size_t extra = 0;
    if (raw[0] < 0x80) {
        code = raw[0];
    } else if ((raw[0] & 0xE0) == 0xC0 && length >= 2) {
        code = (raw[0] & 0x1F);
        extra = 1;
    } else if ((raw[0] & 0xF0) == 0xE0 && length >= 3) {
        code = (raw[0] & 0x0F);
        extra = 2;
    } else if ((raw[0] & 0xF8) == 0xF0 && length >= 4) {
        code = (raw[0] & 0x07);
        extra = 3;
    } else {
        return 0;
    }
    for (std::size_t i = 1; i <= extra; ++i) {
        code = (code << 6) | (raw[i] & 0x3F);
    }
    return code > 0 ? code : 0;
}

} // namespace

PhysicalKey physical_key_of_keysym(std::uint32_t keysym) noexcept {
    return map_keysym(keysym);
}

KeyboardState::KeyboardState(KeyboardState&& other) noexcept
    : context_(other.context_),
      keymap_(other.keymap_),
      state_(other.state_),
      compose_table_(other.compose_table_),
      compose_state_(other.compose_state_) {
    other.context_ = nullptr;
    other.keymap_ = nullptr;
    other.state_ = nullptr;
    other.compose_table_ = nullptr;
    other.compose_state_ = nullptr;
}

KeyboardState& KeyboardState::operator=(KeyboardState&& other) noexcept {
    if (this != &other) {
        this->~KeyboardState();
        new (this) KeyboardState(std::move(other));
    }
    return *this;
}

KeyboardState::~KeyboardState() {
    // The xkb objects are C contexts with plain reference semantics; the
    // unref pairs are the documented ownership contract.
    if (compose_state_ != nullptr) {
        xkb_compose_state_unref(compose_state_);
    }
    if (compose_table_ != nullptr) {
        xkb_compose_table_unref(compose_table_);
    }
    if (state_ != nullptr) {
        xkb_state_unref(state_);
    }
    if (keymap_ != nullptr) {
        xkb_keymap_unref(keymap_);
    }
    if (context_ != nullptr) {
        xkb_context_unref(context_);
    }
}

Result<void> KeyboardState::load_keymap(const char* keymap_string) {
    if (keymap_string == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "KeyboardState::load_keymap: the keymap buffer is null"));
    }
    this->~KeyboardState();
    context_ = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (context_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "KeyboardState::load_keymap: xkb_context_new failed"));
    }
    keymap_ = xkb_keymap_new_from_string(
        context_, keymap_string, XKB_KEYMAP_FORMAT_TEXT_V1,
        XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (keymap_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "KeyboardState::load_keymap: the compositor keymap did not "
            "compile"));
    }
    state_ = xkb_state_new(keymap_);
    if (state_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "KeyboardState::load_keymap: xkb_state_new failed"));
    }

    // The compose table of the session locale: dead-key sequences commit
    // through it; a locale without a compose table simply never commits
    // composed text (the basic keyboard path stays genuine).
    const char* locale = std::getenv("LC_CTYPE");
    if (locale == nullptr || locale[0] == '\0') {
        locale = std::getenv("LANG");
    }
    if (locale == nullptr || locale[0] == '\0') {
        locale = "C";
    }
    compose_table_ = xkb_compose_table_new_from_locale(
        context_, locale, XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (compose_table_ != nullptr) {
        compose_state_ = xkb_compose_state_new(compose_table_,
                                                XKB_COMPOSE_STATE_NO_FLAGS);
    }
    return {};
}

InputModifiers KeyboardState::modifiers() const {
    InputModifiers result;
    if (state_ == nullptr) {
        return result;
    }
    result.shift = xkb_state_mod_name_is_active(
                       state_, XKB_MOD_NAME_SHIFT, XKB_STATE_MODS_EFFECTIVE)
                       > 0;
    result.control = xkb_state_mod_name_is_active(
                         state_, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE)
                         > 0;
    result.alt = xkb_state_mod_name_is_active(
                     state_, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) > 0;
    result.meta = xkb_state_mod_name_is_active(
                      state_, XKB_MOD_NAME_LOGO, XKB_STATE_MODS_EFFECTIVE)
                      > 0;
    return result;
}
KeyboardState::Resolved KeyboardState::repeat_payload(
    std::uint32_t evdev_code) const {
    // A repeat is the same key at the same state as the press that
    // armed it: the payload resolves through the identical translation
    // semantics (one implementation, the press path's resolver) with
    // the compose table untouched - a repeat never re-feeds a
    // completing sequence, its committed text is the raw resolution at
    // the current state.
    Resolved resolved = resolve_key(evdev_code, false);
    if (state_ == nullptr || keymap_ == nullptr) {
        return resolved;
    }
    const xkb_keycode_t keycode = evdev_code + 8;
    const xkb_keysym_t keysym = xkb_state_key_get_one_sym(state_, keycode);
    if (keysym == XKB_KEY_NoSymbol) {
        return resolved;
    }
    // The raw single-code-point text of the held key (the printable
    // gate of the editing session reads the logical key).
    char buffer[8];
    const int length =
        xkb_state_key_get_utf8(state_, keycode, buffer, sizeof(buffer));
    if (length > 0 && length <= 4) {
        resolved.committed_text.assign(buffer,
                                        static_cast<std::size_t>(length));
        resolved.logical_key = decode_first_code_point(
            buffer, static_cast<std::size_t>(length));
    }
    return resolved;
}



void KeyboardState::update_modifiers() {
    // The modifier state is derived per query from xkb_state (the
    // compositor's modifiers event already updated it through the seat).
}

KeyboardState::Resolved KeyboardState::resolve_key(std::uint32_t evdev_code,
                                                   bool pressed) {
    Resolved resolved;
    if (state_ == nullptr || keymap_ == nullptr) {
        return resolved;
    }
    // Linux evdev keycode offset of the protocol.
    const xkb_keycode_t keycode = evdev_code + 8;
    const xkb_keysym_t keysym =
        xkb_state_key_get_one_sym(state_, keycode);
    resolved.physical = map_keysym(keysym);
    resolved.modifiers = modifiers();

    if (!pressed) {
        // The release resolves the physical key only; text is not
        // generated on release.
        return resolved;
    }

    // Compose first: a completing sequence commits its table text and no
    // raw code point (the composed characters are the logical payload).
    if (compose_state_ != nullptr && keysym != XKB_KEY_NoSymbol) {
        const xkb_compose_feed_result feed =
            xkb_compose_state_feed(compose_state_, keysym);
        if (feed == XKB_COMPOSE_FEED_ACCEPTED) {
            const xkb_compose_status status =
                xkb_compose_state_get_status(compose_state_);
            if (status == XKB_COMPOSE_COMPOSED) {
                char buffer[64];
                const int length = xkb_compose_state_get_utf8(
                    compose_state_, buffer, sizeof(buffer));
                if (length > 0) {
                    resolved.committed_text.assign(buffer,
                                                    static_cast<std::size_t>(length));
                    return resolved;
                }
            } else if (status == XKB_COMPOSE_COMPOSING) {
                // The dead key is still composing: no text commits yet.
                return resolved;
            }
            // Cancelled sequences fall through to the raw resolution.
        }
    }

    // The raw single-code-point text of the key at the current state.
    char buffer[8];
    const int length =
        xkb_state_key_get_utf8(state_, keycode, buffer, sizeof(buffer));
    if (length > 0 && length <= 4) {
        // Decode the first UTF-8 code point of the text as the logical
        // key; multi-character payloads are not a single key label.
        const auto* raw = reinterpret_cast<const unsigned char*>(buffer);
        resolved.logical_key =
            decode_first_code_point(raw, static_cast<std::size_t>(length));
        resolved.committed_text.assign(buffer,
                                        static_cast<std::size_t>(length));
    }
    return resolved;
}

bool KeyboardState::key_repeats(std::uint32_t evdev_code) const {
    if (keymap_ == nullptr) {
        return false;
    }
    return xkb_keymap_key_repeats(keymap_, evdev_code + 8) != 0;
}

} // namespace fluido::linux_host
