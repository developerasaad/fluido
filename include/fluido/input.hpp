// Keyboard, pointer and text input.
//
// The window host turns platform events into `Event`s. The state of the
// current frame is in `Context::input`.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <fluido/accessibility.hpp>
#include <fluido/geometry.hpp>
#include <fluido/id.hpp>

namespace fluido {

/// A key that widgets react to. Letters arrive lowercase in `Key::Char`.
struct Key {
    enum class Kind {
        Enter,
        Escape,
        Tab,
        Space,
        Backspace,
        Delete,
        Left,
        Right,
        Up,
        Down,
        Home,
        End,
        PageUp,
        PageDown,
        /// A character key, lowercase.
        Char,
    };

    Kind kind = Kind::Enter;
    /// The character, valid when `kind == Kind::Char`.
    char ch = '\0';

    static constexpr Key Enter() { return Key{Kind::Enter, '\0'}; }
    static constexpr Key Escape() { return Key{Kind::Escape, '\0'}; }
    static constexpr Key Tab() { return Key{Kind::Tab, '\0'}; }
    static constexpr Key Space() { return Key{Kind::Space, '\0'}; }
    static constexpr Key Backspace() { return Key{Kind::Backspace, '\0'}; }
    static constexpr Key Delete() { return Key{Kind::Delete, '\0'}; }
    static constexpr Key Left() { return Key{Kind::Left, '\0'}; }
    static constexpr Key Right() { return Key{Kind::Right, '\0'}; }
    static constexpr Key Up() { return Key{Kind::Up, '\0'}; }
    static constexpr Key Down() { return Key{Kind::Down, '\0'}; }
    static constexpr Key Home() { return Key{Kind::Home, '\0'}; }
    static constexpr Key End() { return Key{Kind::End, '\0'}; }
    static constexpr Key PageUp() { return Key{Kind::PageUp, '\0'}; }
    static constexpr Key PageDown() { return Key{Kind::PageDown, '\0'}; }
    static constexpr Key Char(char c) { return Key{Kind::Char, c}; }

    friend constexpr bool operator==(const Key& a, const Key& b) {
        return a.kind == b.kind && (a.kind != Kind::Char || a.ch == b.ch);
    }
    friend constexpr bool operator!=(const Key& a, const Key& b) { return !(a == b); }
};

/// Modifier keys held during a key press.
struct Modifiers {
    /// Shift.
    bool shift = false;
    /// Control.
    bool ctrl = false;
    /// Alt, or Option on macOS.
    bool alt = false;
    /// The key for shortcuts: Command on macOS, Control elsewhere.
    bool command = false;

    friend bool operator==(const Modifiers&, const Modifiers&) = default;
};

/// Something that happened since the last frame. Positions are in points.
struct Event {
    struct PointerMoved {
        Vec2 pos;
    };
    struct PointerLeft {};
    struct PointerDown {};
    struct PointerUp {};
    struct SecondaryDown {};
    struct Scroll {
        Vec2 delta;
    };
    struct KeyPress {
        Key key;
    };
    struct Text {
        std::string text;
    };
    struct ModifiersChanged {
        Modifiers modifiers;
    };
    struct FocusChanged {
        bool focused;
    };
    struct Paste {
        std::string text;
    };
    struct Preedit {
        std::string text;
        std::optional<std::pair<std::size_t, std::size_t>> cursor;
    };
    struct Access {
        Id id;
        Action action;
    };

    std::variant<
        PointerMoved,
        PointerLeft,
        PointerDown,
        PointerUp,
        SecondaryDown,
        Scroll,
        KeyPress,
        Text,
        ModifiersChanged,
        FocusChanged,
        Paste,
        Preedit,
        Access>
        data;

    /// The pointer moved to this position.
    static Event pointer_moved(const Vec2& pos) { return Event{PointerMoved{pos}}; }
    /// The pointer left the window.
    static Event pointer_left() { return Event{PointerLeft{}}; }
    /// The primary button or a touch went down.
    static Event pointer_down() { return Event{PointerDown{}}; }
    /// The primary button or a touch went up.
    static Event pointer_up() { return Event{PointerUp{}}; }
    /// The secondary button went down.
    static Event secondary_down() { return Event{SecondaryDown{}}; }
    /// The wheel or touchpad scrolled by this many points.
    static Event scroll(const Vec2& delta) { return Event{Scroll{delta}}; }
    /// A key was pressed.
    static Event key(Key key) { return Event{KeyPress{key}}; }
    /// Text was typed.
    static Event text(std::string t) { return Event{Text{std::move(t)}}; }
    /// The modifier keys changed.
    static Event modifiers(Modifiers m) { return Event{ModifiersChanged{m}}; }
    /// The window gained (`true`) or lost focus.
    static Event focus(bool f) { return Event{FocusChanged{f}}; }
    /// Text was pasted from the clipboard.
    static Event paste(std::string t) { return Event{Paste{std::move(t)}}; }
    /// Text an input method is composing. An empty string ends the
    /// composition.
    static Event preedit(
        std::string t, std::optional<std::pair<std::size_t, std::size_t>> cursor) {
        return Event{Preedit{std::move(t), cursor}};
    }
    /// A request from assistive technology, such as a screen reader.
    static Event access(const Id& id, Action action) { return Event{Access{id, std::move(action)}}; }
};

/// Text an input method is composing, shown at the caret of the focused
/// field.
struct Preedit {
    /// The text so far.
    std::string text;
    /// The cursor or selection inside the text, in bytes.
    std::optional<std::pair<std::size_t, std::size_t>> cursor;

    friend bool operator==(const Preedit&, const Preedit&) = default;
};

/// Input state of the current frame.
struct Input {
    /// Pointer position, or `std::nullopt` outside the window.
    std::optional<Vec2> pointer;
    /// How far the pointer moved since the last frame.
    Vec2 delta;
    /// The primary button is down.
    bool down = false;
    /// The primary button went down this frame.
    bool pressed = false;
    /// The primary button went up this frame.
    bool released = false;
    /// The secondary button went down this frame.
    bool secondary_clicked = false;
    /// This frame's press is the second of a double click.
    bool double_clicked = false;
    /// Where the last press started.
    Vec2 press_origin;
    /// Wheel movement this frame. Shift turns vertical movement sideways.
    Vec2 scroll;
    /// Keys pressed this frame. Widgets remove the ones they handle with
    /// `Input::take_key`.
    std::vector<std::pair<Key, Modifiers>> keys;
    /// Text typed or pasted this frame.
    std::string text;
    /// Modifier keys held now.
    Modifiers modifiers;
    /// The window has keyboard focus.
    bool focused = false;
    /// Text an input method is composing. Persists across frames.
    std::optional<Preedit> preedit;

    /// Creates the state of a focused window without input.
    static Input make();

    /// (Internal) starts a frame: clears what lasted one frame and applies
    /// `events`.
    void begin(const std::vector<Event>& events, double time);

    /// (Internal) another frame is needed to deliver everything.
    bool pending() const { return deferred_up_; }

    /// Returns `true` if `key` was pressed this frame and no widget took it.
    bool key(const Key& k) const;

    /// Returns `true` if `key` was pressed this frame, and removes it so
    /// widgets drawn later do not see it.
    bool take_key(const Key& k);

  private:
    double last_press_ = 0.0;
    /// A press and its release in the same frame: the release waits one
    /// frame.
    bool deferred_up_ = false;
};

}  // namespace fluido
