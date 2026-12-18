// Ports of the upstream text_edit unit tests.

#include "test_harness.hpp"

#include "widgets/text_edit_state.hpp"

#include <string>

using fluido::detail::Edit;
using fluido::detail::History;
using fluido::detail::Kind;

FLUIDO_TEST(text_edit, grapheme_and_word_steps) {
    const std::string s = "a\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x9A\x80" "b two";
    // The woman-astronaut sequence is one grapheme.
    const std::size_t b = s.find('b');
    FLUIDO_EXPECT_EQ(fluido::detail::next_grapheme(s, 1), b);
    FLUIDO_EXPECT_EQ(fluido::detail::prev_grapheme(s, b), std::size_t(1));
    const std::size_t two = s.find("two");
    FLUIDO_EXPECT_EQ(fluido::detail::prev_word(s, s.size()), two);
}

FLUIDO_TEST(text_edit, replace_selection) {
    std::string s = "hello world";
    Edit e;
    e.cursor = 0;
    e.anchor = 5;
    e.replace(s, "bye");
    FLUIDO_EXPECT_EQ(s, std::string("bye world"));
    FLUIDO_EXPECT_EQ(e.cursor, std::size_t(3));
}

FLUIDO_TEST(text_edit, clamp_lands_on_char_boundary) {
    {
        Edit e;
        e.cursor = 2;
        e.anchor = 99;
        e.clamp("\xC3\xA9");
        FLUIDO_EXPECT_EQ(e.cursor, std::size_t(2));
        FLUIDO_EXPECT_EQ(e.anchor, std::size_t(2));
    }
    {
        Edit e;
        e.cursor = 1;
        e.clamp("\xC3\xA9");
        FLUIDO_EXPECT_EQ(e.cursor, std::size_t(0));
    }
}

FLUIDO_TEST(text_edit, typing_runs_undo_in_one_step) {
    History h;
    std::string s;
    Edit e;
    std::string ab = "ab";
    for (std::size_t i = 0; i < ab.size(); ++i) {
        fluido::detail::record(h, Kind::Insert, s, e, static_cast<double>(i) * 0.1);
        e.replace(s, std::string(1, ab[i]));
        h.caret = e.cursor;
    }
    // After a pause, typing starts a new step.
    fluido::detail::record(h, Kind::Insert, s, e, 5.0);
    e.replace(s, "c");
    h.caret = e.cursor;
    FLUIDO_EXPECT_EQ(s, std::string("abc"));
    FLUIDO_EXPECT(fluido::detail::step(h, false, s, e));
    FLUIDO_EXPECT_EQ(s, std::string("ab"));
    FLUIDO_EXPECT_EQ(e.cursor, std::size_t(2));
    FLUIDO_EXPECT(fluido::detail::step(h, false, s, e));
    FLUIDO_EXPECT_EQ(s, std::string(""));
    FLUIDO_EXPECT(!fluido::detail::step(h, false, s, e));
    FLUIDO_EXPECT(fluido::detail::step(h, true, s, e));
    FLUIDO_EXPECT(fluido::detail::step(h, true, s, e));
    FLUIDO_EXPECT_EQ(s, std::string("abc"));
}
