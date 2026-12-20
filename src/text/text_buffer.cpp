// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The TextBuffer implementation (include/fluido/text/text_buffer.hpp):
// committed UTF-8 storage with grapheme-validated offsets, the
// selection/caret state, bounded undo/redo over inverse edits and the IME
// composition projection. The surrounding-text and codepoint projections
// are the owning translation points for external protocols.

#include <fluido/text/text_buffer.hpp>

#include <algorithm>
#include <iterator>
#include <utility>

#include "undo_history.hpp"
#include "unicode.hpp"

namespace fluido {

namespace {

// Same shaping bound as the text engine (kMaxTextBytes of text_layout.cpp).
constexpr std::size_t kMaxTextBytes = 1U << 20;
// The surrounding-text window bound of the Wayland text-input protocol
// (4000 bytes); the report stays inside it.
constexpr std::uint32_t kSurroundingWindowBytes = 4000;
// One mask code point per grapheme (U+2022 bullet, UTF-8).
constexpr std::string_view kMaskCodepoint = "\xE2\x80\xA2";

bool contains_newline(std::string_view text) {
    return text.find('\n') != std::string_view::npos ||
           text.find('\r') != std::string_view::npos;
}

// The inverse edit of one replace: the text removed from [start, end) is
// restored by inserting it at start, and an insertion [at, at+size) is
// removed again.
text::TextEdit inverse_edit(const text::TextEdit& edit,
                            const std::string& removed) {
    text::TextEdit result;
    result.start = edit.start;
    result.end = edit.start + static_cast<std::uint32_t>(
                                  edit.replacement.size());
    result.replacement = removed;
    return result;
}

} // namespace

struct TextBuffer::Impl {
    Impl() {
        // The initial boundary caches are valid for the empty text.
        graphemes = text::grapheme_boundaries(text);
        words = text::word_boundaries(text);
        boundaries_revision = content_revision;
    }

    std::string text; // committed, always valid UTF-8

    // Boundary caches of `text` (grapheme and word boundaries as sorted
    // byte offsets including 0 and the length).
    std::vector<std::uint32_t> graphemes;
    std::vector<std::uint32_t> words;
    std::uint64_t boundaries_revision = 0; // content_revision_ they match

    std::uint32_t anchor = 0;
    std::uint32_t caret = 0;

    std::uint64_t content_revision = 0;
    std::uint64_t state_revision = 0;

    text::UndoHistory undo;

    bool composition_active = false;
    TextBuffer::Composition composition{};

    TextBuffer::Purpose purpose = TextBuffer::Purpose::Normal;
    TextBuffer::Hints hints{};
    bool sensitive = false;
    bool single_line = true;

    std::uint32_t selection_start() const noexcept {
        return anchor <= caret ? anchor : caret;
    }
    std::uint32_t selection_end() const noexcept {
        return anchor <= caret ? caret : anchor;
    }
    bool has_selection() const noexcept { return anchor != caret; }

    void ensure_boundaries(std::uint64_t content_revision) {
        if (boundaries_revision == content_revision) {
            return;
        }
        graphemes = text::grapheme_boundaries(text);
        words = text::word_boundaries(text);
        boundaries_revision = content_revision;
    }

    // Remaps one selection offset across [start, end) replaced by
    // `replacement` bytes.
    std::uint32_t remap_offset(std::uint32_t offset, std::uint32_t start,
                               std::uint32_t end,
                               std::uint32_t replacement_size) noexcept {
        if (offset <= start) {
            return offset;
        }
        if (offset >= end) {
            return offset - (end - start) + replacement_size;
        }
        return start; // inside the replaced range
    }
};

TextBuffer::TextBuffer() : impl_(std::make_unique<Impl>()) {}

TextBuffer::TextBuffer(TextBuffer&&) noexcept = default;
TextBuffer& TextBuffer::operator=(TextBuffer&&) noexcept = default;
TextBuffer::~TextBuffer() = default;

const std::string& TextBuffer::text() const noexcept { return impl_->text; }

std::uint32_t TextBuffer::length() const noexcept {
    return static_cast<std::uint32_t>(impl_->text.size());
}

Result<void> TextBuffer::set_text(std::string new_text) {
    if (text::utf8_invalid_offset(new_text) != static_cast<std::size_t>(-1)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::set_text: the text must be valid UTF-8"));
    }
    if (new_text.size() > kMaxTextBytes) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::set_text: the text exceeds the size bound"));
    }
    impl_->text = std::move(new_text);
    impl_->anchor = 0;
    impl_->caret = 0;
    impl_->composition_active = false;
    impl_->composition = Composition{};
    impl_->undo.clear();
    impl_->content_revision += 1;
    impl_->state_revision += 1;
    impl_->boundaries_revision = 0; // force a boundary refresh
    impl_->ensure_boundaries(impl_->content_revision);
    return {};
}

std::uint64_t TextBuffer::content_revision() const noexcept {
    return impl_->content_revision;
}

std::uint64_t TextBuffer::state_revision() const noexcept {
    return impl_->state_revision;
}

bool TextBuffer::is_valid_offset(std::uint32_t byte) const noexcept {
    if (byte > impl_->text.size()) {
        return false;
    }
    if (byte == impl_->text.size()) {
        return true;
    }
    const unsigned char lead = static_cast<unsigned char>(impl_->text[byte]);
    return (lead & 0xC0U) != 0x80U;
}

bool TextBuffer::is_grapheme_boundary(std::uint32_t byte) const noexcept {
    impl_->ensure_boundaries(impl_->content_revision);
    const std::vector<std::uint32_t>& boundaries = impl_->graphemes;
    return std::binary_search(boundaries.begin(), boundaries.end(), byte);
}

std::uint32_t TextBuffer::next_grapheme(std::uint32_t from) const noexcept {
    impl_->ensure_boundaries(impl_->content_revision);
    const std::vector<std::uint32_t>& boundaries = impl_->graphemes;
    const auto it = std::upper_bound(boundaries.begin(), boundaries.end(),
                                     from);
    return it != boundaries.end() ? *it
                                  : static_cast<std::uint32_t>(
                                        impl_->text.size());
}

std::uint32_t TextBuffer::previous_grapheme(std::uint32_t from) const
    noexcept {
    impl_->ensure_boundaries(impl_->content_revision);
    const std::vector<std::uint32_t>& boundaries = impl_->graphemes;
    const auto it = std::lower_bound(boundaries.begin(), boundaries.end(),
                                     from);
    if (it == boundaries.begin()) {
        return 0;
    }
    return *(it - 1);
}

std::uint32_t TextBuffer::next_word(std::uint32_t from) const noexcept {
    impl_->ensure_boundaries(impl_->content_revision);
    const std::vector<std::uint32_t>& boundaries = impl_->words;
    const auto it = std::upper_bound(boundaries.begin(), boundaries.end(),
                                     from);
    return it != boundaries.end() ? *it
                                  : static_cast<std::uint32_t>(
                                        impl_->text.size());
}

std::uint32_t TextBuffer::previous_word(std::uint32_t from) const noexcept {
    impl_->ensure_boundaries(impl_->content_revision);
    const std::vector<std::uint32_t>& boundaries = impl_->words;
    const auto it = std::lower_bound(boundaries.begin(), boundaries.end(),
                                     from);
    if (it == boundaries.begin()) {
        return 0;
    }
    return *(it - 1);
}

std::uint32_t TextBuffer::selection_start() const noexcept {
    return impl_->selection_start();
}

std::uint32_t TextBuffer::selection_end() const noexcept {
    return impl_->selection_end();
}

std::uint32_t TextBuffer::caret() const noexcept { return impl_->caret; }

std::uint32_t TextBuffer::anchor() const noexcept { return impl_->anchor; }

Result<void> TextBuffer::set_selection(std::uint32_t anchor_byte,
                                        std::uint32_t caret_byte) {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::set_selection: a composition is active; commit "
            "or cancel it first"));
    }
    if (!is_grapheme_boundary(anchor_byte) ||
        !is_grapheme_boundary(caret_byte)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::set_selection: offsets must be grapheme "
            "boundaries"));
    }
    if (anchor_byte != impl_->anchor || caret_byte != impl_->caret) {
        impl_->anchor = anchor_byte;
        impl_->caret = caret_byte;
        impl_->state_revision += 1;
    }
    return {};
}

Result<void> TextBuffer::set_caret(std::uint32_t byte) {
    return set_selection(byte, byte);
}

Result<void> TextBuffer::select_all() {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::select_all: a composition is active"));
    }
    impl_->anchor = 0;
    impl_->caret = length();
    impl_->state_revision += 1;
    return {};
}

Result<void> TextBuffer::insert_text(std::uint32_t at,
                                     std::string_view utf8) {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::insert_text: a composition is active"));
    }
    if (text::utf8_invalid_offset(utf8) != static_cast<std::size_t>(-1)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::insert_text: the inserted text must be valid "
            "UTF-8"));
    }
    if (impl_->single_line && contains_newline(utf8)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::insert_text: newline is rejected in single-line "
            "policy"));
    }
    if (impl_->text.size() + utf8.size() > kMaxTextBytes) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::insert_text: the result exceeds the size bound"));
    }
    if (!is_grapheme_boundary(at)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::insert_text: the insertion offset must be a "
            "grapheme boundary"));
    }

    text::TextEdit forward;
    forward.start = at;
    forward.end = at;
    forward.replacement.assign(utf8);
    text::TextEdit backward = inverse_edit(forward, std::string());

    // Typing runs: one grapheme per keystroke coalesces into one undo
    // step.
    const bool coalescible =
        !utf8.empty() && text::grapheme_boundaries(utf8).size() == 2;
    const std::uint32_t new_caret =
        at + static_cast<std::uint32_t>(utf8.size());
    text::UndoEntry entry;
    entry.forward.push_back(forward);
    entry.backward.push_back(backward);
    entry.coalescible = coalescible;
    entry.anchor_before = impl_->anchor;
    entry.caret_before = impl_->caret;
    entry.anchor_after = new_caret;
    entry.caret_after = new_caret;
    impl_->undo.record(std::move(entry));

    impl_->text.insert(at, utf8);
    impl_->anchor = new_caret;
    impl_->caret = new_caret;
    impl_->content_revision += 1;
    impl_->state_revision += 1;
    impl_->boundaries_revision = 0;
    return {};
}

Result<void> TextBuffer::delete_range(std::uint32_t start_byte,
                                      std::uint32_t end_byte) {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::delete_range: a composition is active"));
    }
    if (start_byte > end_byte) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::delete_range: start must not exceed end"));
    }
    if (!is_grapheme_boundary(start_byte) ||
        !is_grapheme_boundary(end_byte)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::delete_range: offsets must be grapheme "
            "boundaries"));
    }
    if (start_byte == end_byte) {
        return {}; // empty range: nothing to delete
    }

    const std::string removed = impl_->text.substr(
        start_byte, end_byte - start_byte);
    // Single-grapheme deletions (repeated backspace) coalesce.
    const bool coalescible = next_grapheme(start_byte) == end_byte;
    const std::uint32_t new_anchor =
        impl_->remap_offset(impl_->anchor, start_byte, end_byte, 0);
    const std::uint32_t new_caret =
        impl_->remap_offset(impl_->caret, start_byte, end_byte, 0);
    text::UndoEntry entry;
    entry.forward.push_back(
        text::TextEdit{start_byte, end_byte, std::string()});
    entry.backward.push_back(inverse_edit(
        entry.forward.back(), removed));
    entry.coalescible = coalescible;
    entry.anchor_before = impl_->anchor;
    entry.caret_before = impl_->caret;
    entry.anchor_after = new_anchor;
    entry.caret_after = new_caret;
    impl_->undo.record(std::move(entry));

    impl_->text.erase(start_byte, end_byte - start_byte);
    impl_->anchor = new_anchor;
    impl_->caret = new_caret;
    impl_->content_revision += 1;
    impl_->state_revision += 1;
    impl_->boundaries_revision = 0;
    return {};
}

Result<void> TextBuffer::replace_range(std::uint32_t start_byte,
                                       std::uint32_t end_byte,
                                       std::string_view utf8) {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::replace_range: a composition is active"));
    }
    if (start_byte > end_byte) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::replace_range: start must not exceed end"));
    }
    if (text::utf8_invalid_offset(utf8) != static_cast<std::size_t>(-1)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::replace_range: the replacement must be valid "
            "UTF-8"));
    }
    if (impl_->single_line && contains_newline(utf8)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::replace_range: newline is rejected in single-line "
            "policy"));
    }
    if (impl_->text.size() - (end_byte - start_byte) + utf8.size() >
        kMaxTextBytes) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::replace_range: the result exceeds the size bound"));
    }
    if (!is_grapheme_boundary(start_byte) ||
        !is_grapheme_boundary(end_byte)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::replace_range: offsets must be grapheme "
            "boundaries"));
    }
    if (start_byte == end_byte && utf8.empty()) {
        return {};
    }

    const std::string removed =
        impl_->text.substr(start_byte, end_byte - start_byte);
    const std::uint32_t replacement_size =
        static_cast<std::uint32_t>(utf8.size());
    // The replacement leaves the caret after the inserted text with a
    // collapsed selection (typing over a selection lands after the typed
    // run).
    const std::uint32_t new_caret = start_byte + replacement_size;

    text::UndoEntry entry;
    entry.forward.push_back(
        text::TextEdit{start_byte, end_byte, std::string(utf8)});
    entry.backward.push_back(inverse_edit(entry.forward.back(), removed));
    // Typing over a selection is still one grapheme per keystroke.
    entry.coalescible = !utf8.empty() &&
                        text::grapheme_boundaries(utf8).size() == 2;
    entry.anchor_before = impl_->anchor;
    entry.caret_before = impl_->caret;
    entry.anchor_after = new_caret;
    entry.caret_after = new_caret;
    impl_->undo.record(std::move(entry));

    impl_->text.replace(start_byte, end_byte - start_byte, utf8);
    impl_->anchor = new_caret;
    impl_->caret = new_caret;
    impl_->content_revision += 1;
    impl_->state_revision += 1;
    impl_->boundaries_revision = 0;
    return {};
}

Result<void> TextBuffer::insert_at_caret(std::string_view utf8) {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::insert_at_caret: a composition is active"));
    }
    if (impl_->has_selection()) {
        return replace_range(impl_->selection_start(), impl_->selection_end(),
                             utf8);
    }
    return insert_text(impl_->caret, utf8);
}

Result<void> TextBuffer::delete_backward() {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::delete_backward: a composition is active"));
    }
    if (impl_->has_selection()) {
        return delete_range(impl_->selection_start(),
                            impl_->selection_end());
    }
    if (impl_->caret == 0) {
        return {};
    }
    return delete_range(previous_grapheme(impl_->caret), impl_->caret);
}

Result<void> TextBuffer::delete_forward() {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::delete_forward: a composition is active"));
    }
    if (impl_->has_selection()) {
        return delete_range(impl_->selection_start(),
                            impl_->selection_end());
    }
    if (impl_->caret >= length()) {
        return {};
    }
    return delete_range(impl_->caret, next_grapheme(impl_->caret));
}

Result<void> TextBuffer::delete_word_backward() {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::delete_word_backward: a composition is active"));
    }
    if (impl_->has_selection()) {
        return delete_range(impl_->selection_start(),
                            impl_->selection_end());
    }
    return delete_range(previous_word(impl_->caret), impl_->caret);
}

Result<void> TextBuffer::delete_word_forward() {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::delete_word_forward: a composition is active"));
    }
    if (impl_->has_selection()) {
        return delete_range(impl_->selection_start(),
                            impl_->selection_end());
    }
    return delete_range(impl_->caret, next_word(impl_->caret));
}

bool TextBuffer::can_undo() const noexcept {
    return impl_->undo.can_undo();
}

bool TextBuffer::can_redo() const noexcept {
    return impl_->undo.can_redo();
}

Result<void> TextBuffer::undo() {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::undo: a composition is active"));
    }
    if (!impl_->undo.can_undo()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::undo: no undo step is available"));
    }
    text::UndoEntry entry = impl_->undo.take_undo();
    // The backward list is the inverse of the forward list reversed.
    for (const text::TextEdit& edit : entry.backward) {
        impl_->text.replace(edit.start, edit.end - edit.start,
                            edit.replacement);
    }
    impl_->anchor = entry.anchor_before;
    impl_->caret = entry.caret_before;
    impl_->content_revision += 1;
    impl_->state_revision += 1;
    impl_->boundaries_revision = 0;
    return {};
}

Result<void> TextBuffer::redo() {
    if (impl_->composition_active) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::redo: a composition is active"));
    }
    if (!impl_->undo.can_redo()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextBuffer::redo: no redo step is available"));
    }
    text::UndoEntry entry = impl_->undo.take_redo();
    for (const text::TextEdit& edit : entry.forward) {
        impl_->text.replace(edit.start, edit.end - edit.start,
                            edit.replacement);
    }
    impl_->anchor = entry.anchor_after;
    impl_->caret = entry.caret_after;
    impl_->content_revision += 1;
    impl_->state_revision += 1;
    impl_->boundaries_revision = 0;
    return {};
}

std::size_t TextBuffer::undo_depth() const noexcept {
    return impl_->undo.undo_depth();
}

bool TextBuffer::has_composition() const noexcept {
    return impl_->composition_active;
}

const TextBuffer::Composition& TextBuffer::composition() const noexcept {
    return impl_->composition;
}

void TextBuffer::cancel_composition() {
    if (!impl_->composition_active) {
        return;
    }
    impl_->composition_active = false;
    impl_->composition = Composition{};
    impl_->state_revision += 1;
}

Result<void> TextBuffer::apply_ime_update(const ImeUpdate& update) {
    if (text::utf8_invalid_offset(update.preedit_text) !=
            static_cast<std::size_t>(-1) ||
        text::utf8_invalid_offset(update.commit_text) !=
            static_cast<std::size_t>(-1)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::apply_ime_update: preedit and commit text must be "
            "valid UTF-8"));
    }
    if (impl_->single_line &&
        (contains_newline(update.preedit_text) ||
         contains_newline(update.commit_text))) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::apply_ime_update: newline is rejected in "
            "single-line policy"));
    }
    if (impl_->text.size() + update.commit_text.size() > kMaxTextBytes) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::apply_ime_update: the result exceeds the size "
            "bound"));
    }

    // The protocol order of the text-input done event: the preedit (or the
    // selection a fresh preedit stands for) collapses to a region, the
    // surrounding bytes around the region are deleted, the commit text
    // replaces the region, and the new preedit installs at the resulting
    // position.
    const bool had_composition = impl_->composition_active;
    std::uint32_t position = had_composition
                                 ? impl_->composition.replacement_start
                                 : impl_->selection_start();
    std::uint32_t region_end = had_composition
                                   ? impl_->composition.replacement_end
                                   : impl_->selection_end();

    text::UndoEntry entry; // one undoable step for the committed change
    entry.coalescible = false;
    entry.anchor_before = impl_->anchor;
    entry.caret_before = impl_->caret;

    // Applies one replace to the live text and records the forward edit
    // plus its inverse (undo reverses the list, so inverses prepend).
    const auto apply_edit = [&](std::uint32_t start, std::uint32_t end,
                                std::string_view replacement) {
        const std::string removed = impl_->text.substr(start, end - start);
        entry.forward.push_back(
            text::TextEdit{start, end, std::string(replacement)});
        entry.backward.insert(
            entry.backward.begin(),
            inverse_edit(entry.forward.back(), removed));
        impl_->text.replace(start, end - start, replacement);
    };

    // 1. Delete the surrounding bytes before the region.
    const std::uint32_t before =
        std::min(update.delete_before, position);
    if (before > 0) {
        apply_edit(position - before, position, std::string_view{});
        position -= before;
        region_end -= before;
    }

    // 2. The commit text replaces the region (the preedit or selection the
    // composition collapsed to); a selection with neither a commit nor a
    // preedit collapses to the cursor.
    if (!update.commit_text.empty()) {
        apply_edit(position, region_end, update.commit_text);
        position += static_cast<std::uint32_t>(update.commit_text.size());
        region_end = position;
    } else if (region_end > position && !had_composition &&
               update.preedit_text.empty()) {
        apply_edit(position, region_end, std::string_view{});
        region_end = position;
    }

    // 3. Delete the surrounding bytes after the region.
    if (update.delete_after > 0) {
        const std::uint32_t room =
            static_cast<std::uint32_t>(impl_->text.size()) > region_end
                ? static_cast<std::uint32_t>(impl_->text.size()) -
                      region_end
                : 0;
        const std::uint32_t after = std::min(update.delete_after, room);
        if (after > 0) {
            apply_edit(region_end, region_end + after, std::string_view{});
        }
    }

    if (!entry.forward.empty()) {
        entry.anchor_after = position;
        entry.caret_after = position;
        impl_->undo.record(std::move(entry));
        impl_->content_revision += 1;
    }

    // The new composition installs at the resulting position: with a
    // commit the region was replaced (empty range at the caret); without
    // one the preedit replaces the remaining region (the selection).
    impl_->composition_active = !update.preedit_text.empty();
    impl_->composition = Composition{};
    if (impl_->composition_active) {
        impl_->composition.text = update.preedit_text;
        impl_->composition.replacement_start = position;
        impl_->composition.replacement_end = region_end;
        if (!update.preedit_cursor_hidden) {
            impl_->composition.cursor_begin = update.preedit_cursor_begin;
            impl_->composition.cursor_end = update.preedit_cursor_end;
        }
    }
    impl_->anchor = position;
    impl_->caret = region_end;
    impl_->state_revision += 1;
    impl_->boundaries_revision = 0;
    return {};
}

std::string TextBuffer::display_text() const {
    if (!impl_->composition_active) {
        return impl_->text;
    }
    const Composition& composition = impl_->composition;
    std::string result;
    result.reserve(impl_->text.size() + composition.text.size());
    result.append(impl_->text, 0, composition.replacement_start);
    result.append(composition.text);
    result.append(impl_->text, composition.replacement_end,
                  std::string::npos);
    return result;
}

std::optional<TextBuffer::Surrounding> TextBuffer::surrounding_text() const {
    if (impl_->sensitive) {
        return std::nullopt; // password policy: no surrounding exposure
    }
    Surrounding report;
    const std::uint32_t length = this->length();
    if (length <= kSurroundingWindowBytes) {
        report.window = impl_->text;
        report.cursor = impl_->caret;
        report.anchor = impl_->anchor;
        return report;
    }
    // A bounded window centered on the selection, edges snapped outward
    // to grapheme boundaries so the window itself stays valid UTF-8 with
    // whole clusters.
    const std::uint32_t center = std::clamp(
        impl_->selection_start(), kSurroundingWindowBytes / 2,
        length - kSurroundingWindowBytes / 2);
    const std::uint32_t start =
        previous_grapheme(center - kSurroundingWindowBytes / 2);
    std::uint32_t end = std::min(start + kSurroundingWindowBytes, length);
    if (end < length) {
        end = next_grapheme(end);
    }
    end = std::min(end, length);
    report.window = impl_->text.substr(start, end - start);
    report.cursor = std::clamp(impl_->caret, start, end) - start;
    report.anchor = std::clamp(impl_->anchor, start, end) - start;
    return report;
}

Result<std::uint32_t> TextBuffer::codepoint_index(
    std::uint32_t byte) const {
    if (!is_valid_offset(byte)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::codepoint_index: the byte offset is invalid"));
    }
    std::uint32_t index = 0;
    std::uint32_t i = 0;
    while (i < byte) {
        const unsigned char lead = static_cast<unsigned char>(impl_->text[i]);
        std::uint32_t size = 1;
        if ((lead & 0x80U) == 0U) {
            size = 1;
        } else if ((lead & 0xE0U) == 0xC0U) {
            size = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
            size = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
            size = 4;
        }
        i += size;
        index += 1;
    }
    return index;
}

Result<std::uint32_t> TextBuffer::byte_offset_of(
    std::uint32_t codepoint_index) const {
    std::uint32_t index = 0;
    std::uint32_t i = 0;
    const std::uint32_t size = length();
    while (i < size && index < codepoint_index) {
        const unsigned char lead = static_cast<unsigned char>(impl_->text[i]);
        std::uint32_t step = 1;
        if ((lead & 0x80U) == 0U) {
            step = 1;
        } else if ((lead & 0xE0U) == 0xC0U) {
            step = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
            step = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
            step = 4;
        }
        i += step;
        index += 1;
    }
    if (index != codepoint_index) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextBuffer::byte_offset_of: the codepoint index is out of "
            "range"));
    }
    return i;
}

void TextBuffer::set_content_purpose(Purpose purpose) noexcept {
    if (impl_->purpose != purpose) {
        impl_->purpose = purpose;
        impl_->state_revision += 1;
    }
}

TextBuffer::Purpose TextBuffer::content_purpose() const noexcept {
    return impl_->purpose;
}

void TextBuffer::set_content_hints(Hints hints) noexcept {
    impl_->hints = hints;
    impl_->state_revision += 1;
}

TextBuffer::Hints TextBuffer::content_hints() const noexcept {
    return impl_->hints;
}

void TextBuffer::set_sensitive(bool sensitive) noexcept {
    if (impl_->sensitive != sensitive) {
        impl_->sensitive = sensitive;
        impl_->state_revision += 1;
    }
}

bool TextBuffer::is_sensitive() const noexcept { return impl_->sensitive; }

void TextBuffer::set_single_line(bool single_line) noexcept {
    if (impl_->single_line != single_line) {
        impl_->single_line = single_line;
        impl_->state_revision += 1;
    }
}

bool TextBuffer::is_single_line() const noexcept {
    return impl_->single_line;
}

std::string TextBuffer::masked_text() const {
    impl_->ensure_boundaries(impl_->content_revision);
    // One mask code point per grapheme cluster; boundaries include 0 and
    // the length, so clusters = boundaries - 1.
    std::string masked;
    masked.reserve((impl_->graphemes.size() - 1) * kMaskCodepoint.size());
    for (std::size_t i = 0; i + 1 < impl_->graphemes.size(); ++i) {
        masked.append(kMaskCodepoint);
    }
    return masked;
}

} // namespace fluido
