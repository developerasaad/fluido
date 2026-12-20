// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <fluido/foundation/error.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// The editing model of one editable target (ARCHITECTURE.txt section 6.2):
// UTF-8 storage with validated byte offsets on grapheme-cluster
// boundaries, a selection/caret, undo/redo with coalescing and bounds, the
// IME composition state and the surrounding-text report external protocols
// consume. Offsets are bytes into the committed text; display-level
// composition is a separate explicit state, never a corruption of the
// committed mapping. Movable, not copyable.
class TextBuffer {
public:
    FLUIDO_API TextBuffer();
    FLUIDO_API TextBuffer(TextBuffer&&) noexcept;
    FLUIDO_API TextBuffer& operator=(TextBuffer&&) noexcept;
    FLUIDO_API ~TextBuffer();
    TextBuffer(const TextBuffer&) = delete;
    TextBuffer& operator=(const TextBuffer&) = delete;

    // --- Content --------------------------------------------------------------
    // The committed text (always valid UTF-8; composition is not part of it).
    FLUIDO_API const std::string& text() const noexcept;
    FLUIDO_API std::uint32_t length() const noexcept;
    // Programmatic replacement of the whole content: validates UTF-8,
    // clears undo/redo and composition, resets the caret to the start.
    FLUIDO_API Result<void> set_text(std::string new_text);

    // Monotonic counters of committed-content changes and of any observable
    // state change (content, selection or composition), for invalidation.
    FLUIDO_API std::uint64_t content_revision() const noexcept;
    FLUIDO_API std::uint64_t state_revision() const noexcept;

    // --- Offsets and navigation ----------------------------------------------
    // True when `byte` is a valid UTF-8 boundary of the committed text
    // (text length included).
    FLUIDO_API bool is_valid_offset(std::uint32_t byte) const noexcept;
    // True when `byte` additionally falls on a grapheme-cluster boundary.
    FLUIDO_API bool is_grapheme_boundary(std::uint32_t byte) const noexcept;
    // Next/previous grapheme-cluster boundary strictly after/before `from`
    // (clamped to the text; `from` itself need not be a boundary).
    FLUIDO_API std::uint32_t next_grapheme(std::uint32_t from) const noexcept;
    FLUIDO_API std::uint32_t previous_grapheme(std::uint32_t from) const
        noexcept;
    // Next/previous word boundary strictly after/before `from`.
    FLUIDO_API std::uint32_t next_word(std::uint32_t from) const noexcept;
    FLUIDO_API std::uint32_t previous_word(std::uint32_t from) const noexcept;

    // --- Selection and caret --------------------------------------------------
    // The normalized selection ends: start <= end, both grapheme
    // boundaries. During an active composition the selection is the
    // composed region.
    FLUIDO_API std::uint32_t selection_start() const noexcept;
    FLUIDO_API std::uint32_t selection_end() const noexcept;
    // The caret (the selection's moving end; equals the anchor when no
    // text is selected).
    FLUIDO_API std::uint32_t caret() const noexcept;
    FLUIDO_API std::uint32_t anchor() const noexcept;
    // Sets the selection by its two ends (grapheme boundaries required).
    // Rejected while a composition is active.
    FLUIDO_API Result<void> set_selection(std::uint32_t anchor_byte,
                                           std::uint32_t caret_byte);
    FLUIDO_API Result<void> set_caret(std::uint32_t byte);
    FLUIDO_API Result<void> select_all();

    // --- Editing ---------------------------------------------------------------
    // Insertion/deletion/replacement by committed byte ranges (grapheme
    // boundaries; ranges are [start, end)). All edits are undoable; an
    // editing keyboard coalesces into one undo step per typing run.
    // Single-line policy (the default) rejects newline characters.
    // Rejected while a composition is active.
    FLUIDO_API Result<void> insert_text(std::uint32_t at,
                                        std::string_view utf8);
    FLUIDO_API Result<void> delete_range(std::uint32_t start_byte,
                                         std::uint32_t end_byte);
    FLUIDO_API Result<void> replace_range(std::uint32_t start_byte,
                                          std::uint32_t end_byte,
                                          std::string_view utf8);
    // Replaces the current selection with `utf8` (insertion at the caret
    // when the selection is empty).
    FLUIDO_API Result<void> insert_at_caret(std::string_view utf8);
    // Deletes the selection, or one grapheme before/after the caret.
    FLUIDO_API Result<void> delete_backward();
    FLUIDO_API Result<void> delete_forward();
    // Word-bound deletion variants of the keyboard policy.
    FLUIDO_API Result<void> delete_word_backward();
    FLUIDO_API Result<void> delete_word_forward();

    // --- Undo/redo ------------------------------------------------------------
    FLUIDO_API bool can_undo() const noexcept;
    FLUIDO_API bool can_redo() const noexcept;
    FLUIDO_API Result<void> undo();
    FLUIDO_API Result<void> redo();
    // Number of undo steps (bounded; the oldest step is dropped).
    FLUIDO_API std::size_t undo_depth() const noexcept;

    // --- IME composition --------------------------------------------------------
    // The explicit composition state; while active, direct editing and
    // selection changes are rejected (cancel or commit first).
    FLUIDO_API bool has_composition() const noexcept;
    struct Composition {
        std::string text; // preedit UTF-8
        std::uint32_t replacement_start = 0; // committed byte offsets the
        std::uint32_t replacement_end = 0;    // preedit replaces
        // Cursor inside the preedit (byte offsets within `text`); both
        // null when the IME hides the cursor.
        std::optional<std::uint32_t> cursor_begin;
        std::optional<std::uint32_t> cursor_end;
    };
    FLUIDO_API const Composition& composition() const noexcept;
    // Drops the composition without any committed change.
    FLUIDO_API void cancel_composition();
    // One IME update in the order the Wayland text-input-v3 done event
    // defines: remove the preedit to the caret, delete the surrounding
    // bytes, insert the committed text, then install the new preedit. The
    // committed part is one undoable step.
    struct ImeUpdate {
        std::string preedit_text;
        std::optional<std::uint32_t> preedit_cursor_begin;
        std::optional<std::uint32_t> preedit_cursor_end;
        bool preedit_cursor_hidden = false;
        std::string commit_text;
        std::uint32_t delete_before = 0; // bytes before the cursor position
        std::uint32_t delete_after = 0;  // bytes after the cursor position
    };
    FLUIDO_API Result<void> apply_ime_update(const ImeUpdate& update);

    // The composed display text: the committed text with the composition's
    // replacement range replaced by the preedit.
    FLUIDO_API std::string display_text() const;

    // --- External protocol projections -----------------------------------------
    // The surrounding-text report external text-input protocols publish: a
    // bounded window of the committed text around the selection with the
    // cursor and anchor as byte offsets into the window. Null while the
    // buffer is sensitive (password policy: no surrounding-text exposure).
    struct Surrounding {
        std::string window;
        std::uint32_t cursor = 0;
        std::uint32_t anchor = 0;
    };
    FLUIDO_API std::optional<Surrounding> surrounding_text() const;

    // Codepoint-index conversion for character-offset-based protocols
    // (AT-SPI Text): index of the code point containing `byte` and the
    // byte offset of a code point index. Invalid arguments fail.
    FLUIDO_API Result<std::uint32_t> codepoint_index(
        std::uint32_t byte) const;
    FLUIDO_API Result<std::uint32_t> byte_offset_of(
        std::uint32_t codepoint_index) const;

    // --- Policy ------------------------------------------------------------------
    // Content purpose/hints published to the host for IME content-type
    // negotiation (typed contract of the runtime host services).
    enum class Purpose : std::uint8_t {
        Normal, Alpha, Digits, Number, Phone, Url, Email, Name, Password,
        Pin, Date, Time, DateTime, Terminal,
    };
    enum class Hint : std::uint8_t {
        Completion, Spellcheck, AutoCapitalization, Lowercase, Uppercase,
        Titlecase, HiddenText, SensitiveData, Latin, Multiline, NoEmoji,
    };
    class Hints {
    public:
        constexpr Hints() = default;
        constexpr void set(Hint hint) noexcept { bits_ |= 1U << std::uint32_t(hint); }
        constexpr bool has(Hint hint) const noexcept {
            return (bits_ & (1U << std::uint32_t(hint))) != 0;
        }
        constexpr std::uint32_t bits() const noexcept { return bits_; }

    private:
        std::uint32_t bits_ = 0;
    };

    FLUIDO_API void set_content_purpose(Purpose purpose) noexcept;
    FLUIDO_API Purpose content_purpose() const noexcept;
    FLUIDO_API void set_content_hints(Hints hints) noexcept;
    FLUIDO_API Hints content_hints() const noexcept;
    // Sensitive (password-like) content: surrounding text is not exposed
    // and copy/cut operations are refused by the owning host-services
    // policy; display masking stays with the view.
    FLUIDO_API void set_sensitive(bool sensitive) noexcept;
    FLUIDO_API bool is_sensitive() const noexcept;
    // Single-line policy rejects newline insertion (the default).
    FLUIDO_API void set_single_line(bool single_line) noexcept;
    FLUIDO_API bool is_single_line() const noexcept;
    // The masked projection of the committed text (one mask code point per
    // grapheme cluster; empty for empty text). The bullet U+2022 is the
    // default mask character.
    FLUIDO_API std::string masked_text() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido
