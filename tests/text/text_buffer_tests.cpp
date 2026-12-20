// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 5 editing model tests (IMPLEMENTATION.txt 11.3): real editing
// sequences over TextBuffer - composed grapheme backspace, word movement,
// selection and deletion, invalid ranges, undo/redo with coalescing and
// redo invalidation, preedit then commit/cancel, the IME update order,
// surrounding text, sensitive-data treatment, codepoint conversion and
// the size bounds.
//
// Composed fixture: "e\xCC\x81g" is e + U+0301 (combining acute) + g:
// 4 bytes, 3 code points, 2 graphemes (e-acute, g); the grapheme
// boundaries are 0, 3, 4.

#include "test_harness.hpp"

#include <string>
#include <string_view>
#include <utility>

#include <fluido/text/text_buffer.hpp>

using namespace fluido;

namespace {

constexpr std::string_view kComposedText = "e\xCC\x81g";

void test_construction_and_set_text() {
    TextBuffer buffer;
    CHECK(buffer.text().empty());
    CHECK_EQ(buffer.length(), 0u);
    CHECK(buffer.set_text("hello").has_value());
    CHECK_EQ(buffer.text(), std::string("hello"));
    CHECK_EQ(buffer.caret(), 0u);
    CHECK_EQ(buffer.undo_depth(), 0u);

    // Invalid UTF-8 is rejected, the content unchanged.
    std::string invalid = "ab";
    invalid.push_back(static_cast<char>(0xFF));
    const std::string before = buffer.text();
    CHECK(!buffer.set_text(invalid).has_value());
    CHECK_EQ(buffer.text(), before);
}

void test_grapheme_navigation() {
    TextBuffer buffer;
    (void)buffer.set_text(std::string(kComposedText));
    CHECK(buffer.is_valid_offset(0u));
    CHECK(buffer.is_valid_offset(1u)); // lead byte of the combining mark
    CHECK(!buffer.is_valid_offset(2u)); // continuation byte of the mark
    CHECK(buffer.is_valid_offset(3u)); // 'g'
    CHECK(buffer.is_valid_offset(4u)); // the end
    CHECK(!buffer.is_valid_offset(5u));

    CHECK(buffer.is_grapheme_boundary(0u));
    CHECK(!buffer.is_grapheme_boundary(1u)); // the accent joins 'e'
    CHECK(!buffer.is_grapheme_boundary(2u));
    CHECK(buffer.is_grapheme_boundary(3u));
    CHECK(buffer.is_grapheme_boundary(4u));

    CHECK_EQ(buffer.next_grapheme(0u), 3u);
    CHECK_EQ(buffer.next_grapheme(3u), 4u);
    CHECK_EQ(buffer.next_grapheme(4u), 4u);
    CHECK_EQ(buffer.previous_grapheme(4u), 3u);
    CHECK_EQ(buffer.previous_grapheme(3u), 0u);
    CHECK_EQ(buffer.previous_grapheme(0u), 0u);
}

void test_word_navigation() {
    TextBuffer buffer;
    (void)buffer.set_text("hello world again");
    // Word boundaries include word starts and ends: the next boundary
    // from the end of "world" is the space, then the start of "again".
    CHECK_EQ(buffer.previous_word(11u), 6u);
    CHECK_EQ(buffer.next_word(6u), 11u);
    CHECK_EQ(buffer.next_word(11u), 12u);
    CHECK_EQ(buffer.next_word(12u), 17u);
    CHECK_EQ(buffer.previous_word(0u), 0u);
}

void test_selection_and_deletion() {
    TextBuffer buffer;
    (void)buffer.set_text("hello world");
    CHECK(buffer.set_selection(0u, 5u).has_value()); // "hello"
    CHECK_EQ(buffer.selection_start(), 0u);
    CHECK_EQ(buffer.selection_end(), 5u);
    CHECK(!buffer.set_selection(0u, 99u).has_value()); // out of range
    (void)buffer.set_selection(0u, 5u);
    CHECK(buffer.delete_range(0u, 5u).has_value());
    CHECK_EQ(buffer.text(), std::string(" world"));

    // Out-of-range and reversed ranges are rejected.
    CHECK(!buffer.delete_range(2u, 1u).has_value());
    CHECK(!buffer.delete_range(0u, 99u).has_value());
    // Mid-cluster offsets of the composed fixture: byte 1 is the accent's
    // lead (not a grapheme boundary), byte 2 its continuation.
    TextBuffer composed;
    (void)composed.set_text(std::string(kComposedText));
    CHECK(!composed.set_selection(1u, 1u).has_value());
    CHECK(!composed.set_selection(2u, 2u).has_value());
    CHECK(composed.set_selection(3u, 3u).has_value());

    // Backspace over a composed grapheme removes the whole cluster.
    TextBuffer backspace;
    (void)backspace.set_text(std::string(kComposedText));
    (void)backspace.set_caret(backspace.length());
    CHECK(backspace.delete_backward().has_value());
    CHECK_EQ(backspace.text(), std::string("e\xCC\x81"));
    CHECK(backspace.delete_backward().has_value());
    CHECK_EQ(backspace.text(), std::string(""));
}

void test_single_line_policy() {
    TextBuffer buffer;
    (void)buffer.set_text("one two");
    CHECK(buffer.is_single_line());
    CHECK(!buffer.insert_text(3u, "\n").has_value());
    CHECK(!buffer.insert_text(3u, "a\nb").has_value());
    buffer.set_single_line(false);
    CHECK(buffer.insert_text(3u, "\n").has_value());
    CHECK_EQ(buffer.text(), std::string("one\n two"));
}

void test_undo_redo_and_coalescing() {
    TextBuffer buffer;
    (void)buffer.set_text("");
    // A typing run: h, e, l, l, o coalesces into one undo step.
    for (const char c : std::string("hello")) {
        CHECK(buffer.insert_at_caret(std::string(1, c)).has_value());
    }
    CHECK_EQ(buffer.undo_depth(), 1u);
    CHECK(buffer.undo().has_value());
    CHECK(buffer.text().empty());
    CHECK(buffer.redo().has_value());
    CHECK_EQ(buffer.text(), std::string("hello"));

    // A fresh edit invalidates the redo stack.
    CHECK(buffer.undo().has_value());
    CHECK(buffer.text().empty());
    CHECK(buffer.insert_at_caret("x").has_value());
    CHECK(!buffer.can_redo());
    CHECK_EQ(buffer.text(), std::string("x"));

    // Repeated backspace coalesces; one undo restores the run.
    (void)buffer.set_text("abcdef"); // clears the history
    (void)buffer.set_caret(6u);
    for (int i = 0; i < 3; ++i) {
        (void)buffer.delete_backward();
    }
    CHECK_EQ(buffer.text(), std::string("abc"));
    CHECK_EQ(buffer.undo_depth(), 1u);
    CHECK(buffer.undo().has_value());
    CHECK_EQ(buffer.text(), std::string("abcdef"));

    // Undo restores the selection.
    (void)buffer.set_text("sample");
    (void)buffer.set_selection(0u, 6u);
    (void)buffer.delete_range(0u, 6u);
    CHECK(buffer.text().empty());
    CHECK(buffer.undo().has_value());
    CHECK_EQ(buffer.text(), std::string("sample"));
    CHECK_EQ(buffer.selection_start(), 0u);
    CHECK_EQ(buffer.selection_end(), 6u);
}

void test_composition_then_commit() {
    TextBuffer buffer;
    (void)buffer.set_text("helloworld");
    (void)buffer.set_caret(5u);

    // Preedit "wor" with an empty replacement range at the caret: the
    // display text inserts the preedit visually; the committed text is
    // untouched.
    TextBuffer::ImeUpdate update;
    update.preedit_text = "wor";
    update.preedit_cursor_begin = 3u;
    update.preedit_cursor_end = 3u;
    CHECK(buffer.apply_ime_update(update).has_value());
    CHECK(buffer.has_composition());
    CHECK_EQ(buffer.composition().text, std::string("wor"));
    CHECK_EQ(buffer.composition().replacement_start, 5u);
    CHECK_EQ(buffer.composition().replacement_end, 5u);
    CHECK_EQ(buffer.display_text(), std::string("helloworworld"));
    CHECK_EQ(buffer.text(), std::string("helloworld"));

    // Direct editing is rejected while composing.
    CHECK(!buffer.insert_at_caret("x").has_value());
    CHECK(!buffer.set_caret(1u).has_value());

    // Commit "wld": the preedit region collapses and the commit text
    // lands at the caret.
    TextBuffer::ImeUpdate commit;
    commit.commit_text = "wld";
    CHECK(buffer.apply_ime_update(commit).has_value());
    CHECK(!buffer.has_composition());
    CHECK_EQ(buffer.text(), std::string("hellowldworld"));

    // The composition commit is one undo step (the preedit itself is
    // never an undo step).
    CHECK_EQ(buffer.undo_depth(), 1u);
    CHECK(buffer.undo().has_value());
    CHECK_EQ(buffer.text(), std::string("helloworld"));
}

void test_composition_cancel() {
    TextBuffer buffer;
    (void)buffer.set_text("edge");
    (void)buffer.set_caret(4u);
    TextBuffer::ImeUpdate update;
    update.preedit_text = "!";
    update.preedit_cursor_begin = 1u;
    update.preedit_cursor_end = 1u;
    CHECK(buffer.apply_ime_update(update).has_value());
    CHECK(buffer.has_composition());
    buffer.cancel_composition();
    CHECK(!buffer.has_composition());
    CHECK_EQ(buffer.text(), std::string("edge"));
    CHECK_EQ(buffer.display_text(), std::string("edge"));
    CHECK_EQ(buffer.caret(), 4u);
}

void test_ime_delete_surrounding() {
    // The protocol order: the region collapses to the cursor, surrounding
    // bytes around it delete, the commit text replaces the region.
    TextBuffer buffer;
    (void)buffer.set_text("abcdefghij");
    (void)buffer.set_caret(5u);
    TextBuffer::ImeUpdate update;
    update.delete_before = 2u; // "de"
    update.delete_after = 1u;  // "f"
    update.commit_text = "X";
    CHECK(buffer.apply_ime_update(update).has_value());
    CHECK_EQ(buffer.text(), std::string("abcXghij"));
    CHECK_EQ(buffer.caret(), 4u);

    // Composition with surrounding deletion measured from the preedit
    // region's edges: preedit "ab" at 5, then 1 byte before it, 2 bytes
    // after it and a commit.
    TextBuffer composed;
    (void)composed.set_text("0123456789");
    (void)composed.set_caret(5u);
    TextBuffer::ImeUpdate preedit;
    preedit.preedit_text = "ab";
    preedit.preedit_cursor_begin = 2u;
    preedit.preedit_cursor_end = 2u;
    CHECK(composed.apply_ime_update(preedit).has_value());
    CHECK(composed.has_composition());
    TextBuffer::ImeUpdate around;
    around.delete_before = 1u; // byte 4
    around.delete_after = 2u;  // bytes 5,6
    around.commit_text = "Z";
    CHECK(composed.apply_ime_update(around).has_value());
    CHECK_EQ(composed.text(), std::string("0123Z789"));
}

void test_selection_replacement_by_composition() {
    // A preedit over a selection replaces it visually; committing
    // replaces it in the committed text.
    TextBuffer buffer;
    (void)buffer.set_text("the quick brown fox");
    (void)buffer.set_selection(4u, 9u); // "quick"
    TextBuffer::ImeUpdate update;
    update.preedit_text = "lazy";
    update.preedit_cursor_begin = 4u;
    update.preedit_cursor_end = 4u;
    CHECK(buffer.apply_ime_update(update).has_value());
    CHECK_EQ(buffer.display_text(), std::string("the lazy brown fox"));
    CHECK_EQ(buffer.text(), std::string("the quick brown fox")); // unchanged
    CHECK_EQ(buffer.composition().replacement_start, 4u);
    CHECK_EQ(buffer.composition().replacement_end, 9u);
    TextBuffer::ImeUpdate commit;
    commit.commit_text = "swift";
    CHECK(buffer.apply_ime_update(commit).has_value());
    CHECK_EQ(buffer.text(), std::string("the swift brown fox"));
}

void test_surrounding_text() {
    TextBuffer buffer;
    (void)buffer.set_text("hello world");
    (void)buffer.set_selection(0u, 5u);
    const auto surrounding = buffer.surrounding_text();
    CHECK(surrounding.has_value());
    if (surrounding.has_value()) {
        CHECK_EQ(surrounding->window, std::string("hello world"));
        CHECK_EQ(surrounding->cursor, 5u);
        CHECK_EQ(surrounding->anchor, 0u);
    }

    // Sensitive content never exposes surrounding text.
    buffer.set_sensitive(true);
    CHECK(!buffer.surrounding_text().has_value());
    CHECK(buffer.is_sensitive());
    buffer.set_sensitive(false);
    CHECK(buffer.surrounding_text().has_value());
}

void test_codepoint_conversion() {
    TextBuffer buffer;
    (void)buffer.set_text(std::string(kComposedText)); // 3 code points, 4 bytes
    CHECK_EQ(buffer.codepoint_index(0u).value_or(0u), 0u);
    CHECK_EQ(buffer.codepoint_index(1u).value_or(0u), 1u);
    CHECK(!buffer.codepoint_index(2u).has_value()); // continuation byte
    CHECK_EQ(buffer.codepoint_index(3u).value_or(0u), 2u);
    CHECK_EQ(buffer.codepoint_index(4u).value_or(0u), 3u);
    CHECK_EQ(buffer.byte_offset_of(0u).value_or(0u), 0u);
    CHECK_EQ(buffer.byte_offset_of(1u).value_or(0u), 1u);
    CHECK_EQ(buffer.byte_offset_of(2u).value_or(0u), 3u);
    CHECK(!buffer.byte_offset_of(9u).has_value());
    CHECK(!buffer.codepoint_index(9u).has_value());
}

void test_masked_text() {
    TextBuffer buffer;
    (void)buffer.set_text("abcd");
    const std::string masked = buffer.masked_text();
    CHECK_EQ(masked.size(), 12u); // four bullets (3 bytes each)
    CHECK_EQ(masked.substr(0, 3), std::string("\xE2\x80\xA2"));
    TextBuffer empty;
    CHECK(empty.masked_text().empty());
    TextBuffer composed;
    (void)composed.set_text(std::string(kComposedText)); // 2 graphemes
    CHECK_EQ(composed.masked_text().size(), 6u);
}

void test_bounds() {
    TextBuffer buffer;
    const std::string long_text(60000, 'x');
    CHECK(buffer.set_text(long_text).has_value());
    // Insertion beyond the bound is rejected (1 MiB bound).
    CHECK(!buffer.insert_text(0u, std::string(1200000, 'y')).has_value());
}

void test_revisions() {
    TextBuffer buffer;
    (void)buffer.set_text("hello");
    const std::uint64_t content0 = buffer.content_revision();
    const std::uint64_t state0 = buffer.state_revision();
    (void)buffer.set_caret(2u);
    CHECK_EQ(buffer.content_revision(), content0);
    CHECK(buffer.state_revision() > state0);
    const std::uint64_t state1 = buffer.state_revision();
    (void)buffer.set_caret(2u); // same caret: no state change
    CHECK_EQ(buffer.state_revision(), state1);
    (void)buffer.insert_at_caret("a");
    CHECK(buffer.content_revision() > content0);
    CHECK(buffer.state_revision() > state1);
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    test_construction_and_set_text();
    test_grapheme_navigation();
    test_word_navigation();
    test_selection_and_deletion();
    test_single_line_policy();
    test_undo_redo_and_coalescing();
    test_composition_then_commit();
    test_composition_cancel();
    test_ime_delete_surrounding();
    test_selection_replacement_by_composition();
    test_surrounding_text();
    test_codepoint_conversion();
    test_masked_text();
    test_bounds();
    test_revisions();
    return ::fluido::test::summary("text_buffer_tests");
}
