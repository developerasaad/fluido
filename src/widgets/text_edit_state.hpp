// Internal state and helpers of the text field widget, shared with its
// tests. Port of the private parts of widgets/text_edit.rs.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fluido::detail {

/// Cursor and selection of a text field. Indices are byte offsets into the
/// UTF-8 text.
struct Edit {
    std::size_t cursor = 0;
    std::size_t anchor = 0;
    float scroll = 0.0f;
    double blink = 0.0;

    /// The selection: (min, max) of cursor and anchor.
    std::pair<std::size_t, std::size_t> range() const {
        return {std::min(cursor, anchor), std::max(cursor, anchor)};
    }
    /// Moves cursor and anchor onto character boundaries inside `s`.
    void clamp(std::string_view s);
    /// Replaces the selection with `with` and puts the caret after it.
    void replace(std::string& s, std::string_view with);
};

/// Kinds of edits. Runs of the same kind undo in one step.
enum class Kind {
    None,
    Insert,
    Delete,
    /// Paste, cut, new line, clear: always a step of its own.
    Other,
};

/// One undo step: the whole text and the selection before it.
struct Snap {
    std::string text;
    std::size_t cursor = 0;
    std::size_t anchor = 0;
};

/// Undo and redo stacks of one field.
struct History {
    std::vector<Snap> undo;
    std::vector<Snap> redo;
    /// Text after the last edit seen here. Anything else was changed by the
    /// app, which starts a new history.
    std::optional<std::string> known;
    Kind kind = Kind::None;
    double at = 0.0;
    std::size_t caret = 0;
};

inline constexpr std::size_t UNDO_LIMIT = 200;
/// A pause this long starts a new undo step even in a run of typing.
inline constexpr double UNDO_PAUSE = 1.2;

/// Records the state before a change. Runs of the same kind merge.
inline void record(History& h, Kind kind, std::string_view text, const Edit& e, double now) {
    const bool merge = kind != Kind::Other && kind == h.kind
                    && now - h.at < UNDO_PAUSE && e.cursor == h.caret && !h.undo.empty();
    if (!merge) {
        h.undo.push_back(Snap{std::string(text), e.cursor, e.anchor});
        if (h.undo.size() > UNDO_LIMIT) {
            h.undo.erase(h.undo.begin());
        }
    }
    h.redo.clear();
    h.kind = kind;
    h.at = now;
}

/// Steps back (`redo == false`) or forward. Returns true if something
/// changed.
inline bool step(History& h, bool redo, std::string& text, Edit& e) {
    std::vector<Snap>& from = redo ? h.redo : h.undo;
    std::vector<Snap>& to = redo ? h.undo : h.redo;
    if (from.empty()) {
        return false;
    }
    Snap s = std::move(from.back());
    from.pop_back();
    to.push_back(Snap{std::exchange(text, std::move(s.text)), e.cursor, e.anchor});
    e.cursor = s.cursor;
    e.anchor = s.anchor;
    h.kind = Kind::None;
    return true;
}

/// Byte offset of the start of the grapheme cluster before `i`.
std::size_t prev_grapheme(std::string_view s, std::size_t i);
/// Byte offset of the end of the grapheme cluster at `i`.
std::size_t next_grapheme(std::string_view s, std::size_t i);
/// Byte offset of the start of the word before `i`.
std::size_t prev_word(std::string_view s, std::size_t i);
/// Byte offset of the end of the word at `i`.
std::size_t next_word(std::string_view s, std::size_t i);

}  // namespace fluido::detail
