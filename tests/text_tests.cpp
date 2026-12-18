// Ports of the text unit tests of rust-glass (text.rs). These need the text
// stack, so they only build with FLUIDO_WITH_TEXT.

#include "test_harness.hpp"

#include <fluido/text.hpp>

using namespace fluido;

namespace {

TextEngine& engine() {
    static TextEngine t;
    return t;
}

}  // namespace

FLUIDO_TEST(text, caret_and_hit_agree) {
    TextEngine& t = engine();
    auto l = t.layout("Hello glass", TextStyle::make(16.0f));
    for (std::size_t i = 0; i <= 11; ++i) {
        const auto [x, top, h] = l->caret(i);
        FLUIDO_EXPECT_EQ(l->hit(vec2(x, top + h * 0.5f)), i);
    }
}

FLUIDO_TEST(text, multi_line_offsets) {
    TextEngine& t = engine();
    auto l = t.layout("ab\ncd", TextStyle::make(16.0f));
    FLUIDO_EXPECT_EQ(l->lines().size(), std::size_t(2));
    const auto [x, top, h] = l->caret(3);
    (void)x;
    (void)h;
    FLUIDO_EXPECT_NEAR(top, l->lines()[1].top, 1e-4);
    FLUIDO_EXPECT_EQ(l->hit(vec2(0.0f, l->lines()[1].top + 1.0f)), std::size_t(3));
}

FLUIDO_TEST(text, caret_after_a_final_newline_sits_on_the_next_line) {
    TextEngine& t = engine();
    auto l = t.layout("ab\n", TextStyle::make(16.0f));
    FLUIDO_EXPECT_EQ(l->lines().size(), std::size_t(2));
    auto typed = t.layout("ab\nc", TextStyle::make(16.0f));
    const auto [ax, atop, ah] = l->caret(3);
    const auto [bx, btop, bh] = typed->caret(3);
    (void)ax;
    (void)bx;
    FLUIDO_EXPECT_NEAR(atop, btop, 1e-4);
    FLUIDO_EXPECT_NEAR(ah, bh, 1e-4);
    FLUIDO_EXPECT_NEAR(l->size.y, typed->size.y, 1e-4);
}

FLUIDO_TEST(text, layout_is_cached) {
    TextEngine& t = engine();
    auto a = t.layout("same", TextStyle::make(14.0f));
    auto b = t.layout("same", TextStyle::make(14.0f));
    FLUIDO_EXPECT(a == b);
}

FLUIDO_TEST(text, wrapping_respects_the_width) {
    TextEngine& t = engine();
    auto l = t.layout("the quick brown fox jumps", TextStyle::make(16.0f).with_wrap(100.0f));
    FLUIDO_EXPECT(l->lines().size() > 1);
    FLUIDO_EXPECT(l->size.x <= 100.5f);
}

FLUIDO_TEST(text, complex_script_shapes_through_fallback) {
    TextEngine& t = engine();
    // "marhaba" in Arabic: shaped RTL through the fallback chain.
    auto l = t.layout("\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7", TextStyle::make(16.0f));
    FLUIDO_EXPECT(l->glyphs().size() >= 5);
    FLUIDO_EXPECT(l->size.x > 10.0f);
}

FLUIDO_TEST(text, glyph_and_icon_rasterize_into_the_atlas) {
    TextEngine& t = engine();
    t.begin_frame(2.0f, 0.0);
    auto l = t.layout("Atlas", TextStyle::make(16.0f));
    bool any = false;
    for (const Glyph& g : l->glyphs()) {
        if (t.glyph(g, 32.0f, g.pos * 2.0f)) {
            any = true;
        }
    }
    FLUIDO_EXPECT(any);
    FLUIDO_EXPECT(t.icon(Icon::Search, 32).has_value());
    FLUIDO_EXPECT(!t.uploads().empty());
}
