// Port of widgets/text_edit.rs: one line, several lines, password and
// search fields. See text_edit.hpp.

#include "text_edit_state.hpp"

#include "text/utf8.hpp"

#include <fluido/widgets/text_edit.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <unicode/ubrk.h>

namespace fluido::detail {

namespace {

/// UTF-8 byte offset of every break the iterator reports, in order.
template <UBreakIteratorType KIND>
std::vector<std::size_t> boundaries(std::string_view s) {
    // ICU breaks over UTF-16; convert and map back to UTF-8 bytes.
    std::vector<UChar> utf16;
    utf16.reserve(s.size());
    std::vector<std::size_t> map16to8;
    map16to8.reserve(s.size() + 1);
    std::size_t at = 0;
    while (at < s.size()) {
        const auto c = text::utf8::decode(s, at);
        std::uint32_t cp = c.cp;
        if (cp > 0x10FFFF) {
            cp = 0xFFFD;
        }
        if (cp <= 0xFFFF) {
            map16to8.push_back(at);
            utf16.push_back(static_cast<UChar>(cp));
            if (cp >= 0xD800 && cp <= 0xDFFF) {
                utf16.push_back(static_cast<UChar>(0xFFFD));
                map16to8.push_back(at);
            }
        } else {
            cp -= 0x10000;
            map16to8.push_back(at);
            utf16.push_back(static_cast<UChar>(0xD800 + (cp >> 10)));
            utf16.push_back(static_cast<UChar>(0xDC00 + (cp & 0x3FF)));
            map16to8.push_back(at);
        }
        at += c.len;
    }
    map16to8.push_back(s.size());

    std::vector<std::size_t> out;
    UErrorCode err = U_ZERO_ERROR;
    UBreakIterator* it =
        ubrk_open(KIND, "", utf16.data(), static_cast<int>(utf16.size()), &err);
    if (U_FAILURE(err) || it == nullptr) {
        // Without a segmenter every character stands alone.
        out.push_back(0);
        at = 0;
        while (at < s.size()) {
            at += text::utf8::decode(s, at).len;
            out.push_back(at);
        }
        out.push_back(s.size());
        return out;
    }
    const auto to8 = [&](int32_t u) {
        std::size_t k = static_cast<std::size_t>(u);
        if (k > map16to8.size() - 1) {
            k = map16to8.size() - 1;
        }
        return map16to8[k];
    };
    for (int32_t b = ubrk_first(it); b != UBRK_DONE; b = ubrk_next(it)) {
        out.push_back(to8(b));
    }
    ubrk_close(it);
    return out;
}

/// One word-break segment and whether it is a word (letters or numbers).
struct WordSegment {
    std::size_t start;
    std::size_t end;
    bool word;
};

std::vector<WordSegment> word_segments(std::string_view s) {
    // Convert to UTF-16 once; ICU reports a rule status per boundary that
    // says whether the segment before it is a word.
    std::vector<UChar> utf16;
    utf16.reserve(s.size());
    std::vector<std::size_t> map16to8;
    map16to8.reserve(s.size() + 1);
    std::size_t at = 0;
    while (at < s.size()) {
        const auto c = text::utf8::decode(s, at);
        std::uint32_t cp = c.cp > 0x10FFFF ? 0xFFFD : c.cp;
        if (cp <= 0xFFFF) {
            map16to8.push_back(at);
            utf16.push_back(static_cast<UChar>(cp));
        } else {
            cp -= 0x10000;
            map16to8.push_back(at);
            utf16.push_back(static_cast<UChar>(0xD800 + (cp >> 10)));
            utf16.push_back(static_cast<UChar>(0xDC00 + (cp & 0x3FF)));
            map16to8.push_back(at);
        }
        at += c.len;
    }
    map16to8.push_back(s.size());
    const auto to8 = [&](int32_t u) {
        std::size_t k = static_cast<std::size_t>(u);
        if (k > map16to8.size() - 1) {
            k = map16to8.size() - 1;
        }
        return map16to8[k];
    };

    std::vector<WordSegment> out;
    UErrorCode err = U_ZERO_ERROR;
    UBreakIterator* it =
        ubrk_open(UBRK_WORD, "", utf16.data(), static_cast<int>(utf16.size()), &err);
    if (U_FAILURE(err) || it == nullptr) {
        WordSegment all{0, s.size(), true};
        return {all};
    }
    std::size_t start = 0;
    for (int32_t b = ubrk_first(it); b != UBRK_DONE; b = ubrk_next(it)) {
        const std::size_t end = to8(b);
        if (end > start) {
            const int status = ubrk_getRuleStatus(it);
            out.push_back(WordSegment{
                start, end,
                status == UBRK_WORD_LETTER || status == UBRK_WORD_NUMBER
                    || status == UBRK_WORD_IDEO || status == UBRK_WORD_KANA});
        }
        start = end;
    }
    ubrk_close(it);
    return out;
}

}  // namespace

void Edit::clamp(std::string_view s) {
    const auto fix = [&](std::size_t i) {
        std::size_t j = std::min(i, s.size());
        while (j > 0 && j < s.size()
               && (static_cast<unsigned char>(s[j]) & 0xC0) == 0x80) {
            --j;
        }
        return j;
    };
    cursor = fix(cursor);
    anchor = fix(anchor);
}

void Edit::replace(std::string& s, std::string_view with) {
    const auto [a, b] = range();
    s.replace(a, b - a, with);
    cursor = a + with.size();
    anchor = cursor;
}

std::size_t prev_grapheme(std::string_view s, std::size_t i) {
    const std::vector<std::size_t> b = boundaries<UBRK_CHARACTER>(s.substr(0, i));
    std::size_t out = 0;
    for (const std::size_t x : b) {
        if (x < i) {
            out = x;
        }
    }
    return out;
}

std::size_t next_grapheme(std::string_view s, std::size_t i) {
    if (i >= s.size()) {
        return s.size();
    }
    const std::vector<std::size_t> b = boundaries<UBRK_CHARACTER>(s);
    for (const std::size_t x : b) {
        if (x > i) {
            return x;
        }
    }
    return s.size();
}

std::size_t prev_word(std::string_view s, std::size_t i) {
    // Start of the last word that begins before `i`; the prefix may cut a
    // word in half, and that partial word still counts.
    std::size_t out = 0;
    for (const WordSegment& seg : word_segments(s)) {
        if (seg.start >= i) {
            break;
        }
        if (seg.word) {
            out = seg.start;
        }
    }
    return out;
}

std::size_t next_word(std::string_view s, std::size_t i) {
    // End of the first word that reaches past `i`.
    for (const WordSegment& seg : word_segments(s)) {
        if (seg.word && seg.end > i) {
            return seg.end;
        }
    }
    return s.size();
}

}  // namespace fluido::detail

namespace fluido {

namespace {

constexpr bool is_macos_platform() {
#if defined(__APPLE__)
    return true;
#else
    return false;
#endif
}

/// Horizontal pieces of the byte range `a..b` per line: (x0, x1, top,
/// height).
std::vector<std::tuple<float, float, float, float>> spans(
    const TextLayout& l, std::size_t a, std::size_t b) {
    std::vector<std::tuple<float, float, float, float>> out;
    for (const TextLine& ln : l.lines()) {
        const std::size_t s0 = std::max(a, ln.start);
        const std::size_t s1 = std::min(b, ln.end);
        if (s0 >= s1) {
            continue;
        }
        const auto x = [&](std::size_t i) {
            for (auto it = ln.stops.rbegin(); it != ln.stops.rend(); ++it) {
                if (it->first <= i) {
                    return it->second;
                }
            }
            return 0.0f;
        };
        out.emplace_back(x(s0), x(s1), ln.top, ln.height);
    }
    return out;
}

std::size_t line_start(std::string_view s, std::size_t i, bool all) {
    if (all) {
        return 0;
    }
    const std::size_t p = s.substr(0, i).rfind('\n');
    return p == std::string_view::npos ? 0 : p + 1;
}

std::size_t line_end(std::string_view s, std::size_t i, bool all) {
    if (all) {
        return s.size();
    }
    const std::size_t p = s.substr(i).find('\n');
    return p == std::string_view::npos ? s.size() : i + p;
}

bool codepoint_is_control(std::uint32_t cp) {
    return cp <= 0x1F || (cp >= 0x7F && cp <= 0x9F);
}

bool codepoint_is_whitespace(std::uint32_t cp) {
    switch (cp) {
        case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x20:
        case 0x85: case 0xA0: case 0x1680: case 0x2028: case 0x2029:
        case 0x202F: case 0x205F: case 0x3000:
            return true;
        default:
            return cp >= 0x2000 && cp <= 0x200A;
    }
}

std::size_t count_graphemes(std::string_view s) {
    if (s.empty()) {
        return 0;
    }
    std::size_t n = 0;
    std::size_t at = 0;
    while (at < s.size()) {
        at = detail::next_grapheme(s, at);
        ++n;
    }
    return n;
}

std::size_t count_codepoints(std::string_view s) {
    std::size_t n = 0;
    for (std::size_t at = 0; at < s.size();) {
        at += text::utf8::decode(s, at).len;
        ++n;
    }
    return n;
}

}  // namespace

TextEdit::TextEdit(std::string* text)
    : text_(text) {}

TextEdit& TextEdit::set_hint(std::string_view hint) {
    hint_ = hint;
    return *this;
}

TextEdit& TextEdit::set_icon(Icon icon) {
    icon_ = icon;
    return *this;
}

TextEdit& TextEdit::password() {
    password_ = true;
    return *this;
}

TextEdit& TextEdit::set_rows(std::size_t rows) {
    rows_ = std::max(rows, std::size_t{1});
    return *this;
}

TextEdit& TextEdit::set_width(float width) {
    width_ = width;
    return *this;
}

TextEdit& TextEdit::search() {
    icon_ = Icon::Search;
    clear_button_ = true;
    return *this;
}

Response TextEdit::ui(Ui& ui) {
    const bool multi = rows_ > 1;
    const float font = ui.ctx->theme.body_size;
    const float line = std::ceil(font * 1.28f);
    const float h =
        multi ? line * static_cast<float>(rows_) + 22.0f : ui.ctx->theme.control_height;
    const float w = width_ ? *width_ : std::clamp(ui.available_width(), 80.0f, 420.0f);
    Response r = ui.allocate_response(vec2(w, h), Sense::Drag);
    const Id id = r.id;
    ui.ctx->focusable(id);
    detail::Edit e = ui.ctx->get<detail::Edit>(id);
    detail::History hist = ui.ctx->take<detail::History>(id.with("undo"));
    if (!hist.known || *hist.known != *text_) {
        // Changed by the app: older steps would undo its change.
        detail::History fresh;
        fresh.known = *text_;
        hist = std::move(fresh);
    }
    const double now = ui.ctx->time;
    if (r.hovered) {
        ui.ctx->cursor = Cursor::Text;
    }
    const Corner corner = multi ? Corner::radius_of(16.0f) : Corner::capsule();
    float left = 14.0f;
    if (icon_) {
        left += 22.0f;
    }
    const bool show_clear = clear_button_ && !text_->empty();
    const float right = show_clear ? 34.0f : 14.0f;
    const float top = multi ? 11.0f : (h - line) * 0.5f;
    const Rect inner{
        r.rect.min + vec2(left, top),
        r.rect.max - vec2(right, multi ? 11.0f : 0.0f)};
    TextStyle st = TextStyle::make(font);
    if (multi) {
        st = st.with_wrap(inner.width());
    }

    const std::string before = *text_;
    e.clamp(*text_);
    if (r.pressed) {
        ui.ctx->set_focus(id);
        r.focused = true;
        e.blink = now;
    }
    if (const auto v = ui.ctx->take_access_text(id)) {
        detail::record(hist, detail::Kind::Other, *text_, e, now);
        *text_ = *v;
        e.cursor = text_->size();
        e.anchor = e.cursor;
    }
    // While an input method composes, keys belong to it.
    const std::optional<Preedit> preedit =
        (r.focused && !password_) ? ui.ctx->input.preedit : std::nullopt;
    if (r.focused && !preedit) {
        const auto keys = ui.ctx->input.keys;
        std::string typed;
        for (std::size_t at = 0; at < ui.ctx->input.text.size();) {
            const auto c = text::utf8::decode(ui.ctx->input.text, at);
            if (!codepoint_is_control(c.cp) || (multi && c.cp == '\n')) {
                typed.append(ui.ctx->input.text.substr(at, c.len));
            }
            at += c.len;
        }
        for (const auto& [k, m] : keys) {
            e.blink = now;
            const bool word = m.ctrl || m.alt;
            std::optional<std::size_t> moved;
            if (k.kind == Key::Kind::Left && !m.shift && e.cursor != e.anchor) {
                moved = e.range().first;
            } else if (k.kind == Key::Kind::Right && !m.shift && e.cursor != e.anchor) {
                moved = e.range().second;
            } else if (k.kind == Key::Kind::Left) {
                moved = word ? detail::prev_word(*text_, e.cursor)
                             : detail::prev_grapheme(*text_, e.cursor);
            } else if (k.kind == Key::Kind::Right) {
                moved = word ? detail::next_word(*text_, e.cursor)
                             : detail::next_grapheme(*text_, e.cursor);
            } else if ((k.kind == Key::Kind::Up || k.kind == Key::Kind::Down) && multi) {
                auto l = ui.layout_text(*text_, st);
                const auto [x, y0, lh] = l->caret(e.cursor);
                const float y = y0 + lh * (k.kind == Key::Kind::Up ? -0.5f : 1.5f);
                if (y < 0.0f) {
                    moved = 0;
                } else if (y > l->size.y) {
                    moved = text_->size();
                } else {
                    moved = l->hit(vec2(x, y));
                }
            } else if (k.kind == Key::Kind::Home || k.kind == Key::Kind::Up) {
                moved = line_start(*text_, e.cursor, k.kind == Key::Kind::Up);
            } else if (k.kind == Key::Kind::End || k.kind == Key::Kind::Down) {
                moved = line_end(*text_, e.cursor, k.kind == Key::Kind::Down);
            }
            if (moved) {
                e.cursor = *moved;
                if (!m.shift) {
                    e.anchor = *moved;
                }
                continue;
            }
            if (k.kind == Key::Kind::Backspace || k.kind == Key::Kind::Delete) {
                if (e.cursor == e.anchor) {
                    e.anchor =
                        k.kind == Key::Kind::Backspace
                            ? (word ? detail::prev_word(*text_, e.cursor)
                                    : detail::prev_grapheme(*text_, e.cursor))
                            : (word ? detail::next_word(*text_, e.cursor)
                                    : detail::next_grapheme(*text_, e.cursor));
                }
                if (e.cursor != e.anchor) {
                    const detail::Kind kind =
                        e.range().second - e.range().first > 4 ? detail::Kind::Other
                                                               : detail::Kind::Delete;
                    detail::record(hist, kind, *text_, e, now);
                    e.replace(*text_, "");
                }
            } else if (k.kind == Key::Kind::Enter && multi) {
                detail::record(hist, detail::Kind::Other, *text_, e, now);
                e.replace(*text_, "\n");
            } else if (k.kind == Key::Kind::Escape || k.kind == Key::Kind::Enter) {
                ui.ctx->set_focus(std::nullopt);
                r.focused = false;
            } else if (k.kind == Key::Kind::Char && k.ch == 'a' && m.command) {
                e.anchor = 0;
                e.cursor = text_->size();
            } else if (k.kind == Key::Kind::Char && k.ch == 'z' && m.command) {
                detail::step(hist, m.shift, *text_, e);
            } else if (k.kind == Key::Kind::Char && k.ch == 'y' && m.command
                       && !is_macos_platform()) {
                detail::step(hist, true, *text_, e);
            } else if (k.kind == Key::Kind::Char && (k.ch == 'c' || k.ch == 'x') && m.command
                       && !password_) {
                const auto [a, b] = e.range();
                if (a != b) {
                    ui.ctx->host_commands.push_back(
                        HostCommand::copy(text_->substr(a, b - a)));
                    if (k.ch == 'x') {
                        detail::record(hist, detail::Kind::Other, *text_, e, now);
                        e.replace(*text_, "");
                    }
                }
            }
        }
        if (!typed.empty()) {
            // A single character continues a run of typing; a space ends
            // the word, so the next one starts a new step.
            const bool one = count_graphemes(typed) == 1 && e.cursor == e.anchor;
            const detail::Kind kind = one ? detail::Kind::Insert : detail::Kind::Other;
            detail::record(hist, kind, *text_, e, now);
            e.replace(*text_, typed);
            bool all_white = true;
            for (std::size_t at = 0; at < typed.size();) {
                const auto c = text::utf8::decode(typed, at);
                if (!codepoint_is_whitespace(c.cp)) {
                    all_white = false;
                    break;
                }
                at += c.len;
            }
            if (all_white) {
                hist.kind = detail::Kind::None;
            }
            e.blink = now;
        }
    }

    std::string shown;
    if (password_) {
        // One bullet per code point, in UTF-8.
        shown.reserve(count_codepoints(*text_) * 3);
        for (std::size_t at = 0; at < text_->size();) {
            at += text::utf8::decode(*text_, at).len;
            shown.append("\xE2\x80\xA2");
        }
    } else {
        shown = *text_;
    }
    // Byte offsets differ between the text and its dots.
    const auto to_shown = [&](std::size_t i) {
        return password_ ? count_codepoints(text_->substr(0, i)) * 3 : i;
    };
    const auto from_shown = [&](std::size_t i) {
        if (!password_) {
            return i;
        }
        const std::size_t nth = i / 3;
        if (nth >= count_codepoints(*text_)) {
            return text_->size();
        }
        std::size_t at = 0;
        for (std::size_t n = 0; n < nth; ++n) {
            at += text::utf8::decode(*text_, at).len;
        }
        return at;
    };
    auto l = ui.layout_text(shown, st);
    if (r.held && !preedit && r.pointer) {
        const Vec2 q =
            *r.pointer - inner.min
            + (multi ? vec2(0.0f, e.scroll) : vec2(e.scroll, 0.0f));
        e.cursor = from_shown(l->hit(q));
        if (r.pressed && !ui.ctx->input.modifiers.shift) {
            e.anchor = e.cursor;
        }
    }
    if (r.double_clicked) {
        e.anchor = detail::prev_word(
            *text_, std::max(detail::next_grapheme(*text_, e.cursor), e.cursor));
        e.cursor = detail::next_word(*text_, e.anchor);
    }

    // The composition is drawn in place of the selection, underlined.
    const auto [a, b] = e.range();
    const std::size_t sa = to_shown(a);
    const std::size_t sb = to_shown(b);
    std::optional<std::pair<std::size_t, std::size_t>> composing;
    std::size_t caret = to_shown(e.cursor);
    if (preedit) {
        const std::string s = shown.substr(0, sa) + preedit->text + shown.substr(sb);
        caret = sa + (preedit->cursor
                          ? std::min(preedit->cursor->second, preedit->text.size())
                          : preedit->text.size());
        l = ui.layout_text(s, st);
        composing = std::make_pair(sa, sa + preedit->text.size());
    }

    // Keep the caret visible.
    const auto [cx, cy, ch] = l->caret(caret);
    if (multi) {
        const float view = inner.height();
        if (cy < e.scroll) {
            e.scroll = cy;
        }
        if (cy + ch > e.scroll + view) {
            e.scroll = cy + ch - view;
        }
        e.scroll = std::clamp(e.scroll, 0.0f, std::max(l->size.y - view, 0.0f));
    } else {
        const float view = inner.width();
        if (cx < e.scroll) {
            e.scroll = cx;
        }
        if (cx > e.scroll + view) {
            e.scroll = cx - view;
        }
        e.scroll = std::clamp(e.scroll, 0.0f, std::max(l->size.x - view, 0.0f));
    }
    ui.ctx->set(id, e);
    if (before != *text_ || !hist.known) {
        hist.known = *text_;
    }
    hist.caret = e.cursor;
    ui.ctx->set(id.with("undo"), hist);

    const float f = ui.ctx->animate_bool(id.with("f"), r.focused, Tuning::SMOOTH());
    const float hov = ui.ctx->animate_bool(id.with("h"), r.hovered, Tuning::SNAP());
    const Color accent = ui.ctx->theme.accent;
    Surface s = ui.surface;
    if (ui.surface.is_glass()) {
        const Color c = s.fill_color();
        ui.painter().fill(r.rect, corner, c.fade(1.0f + 0.4f * hov));
    } else {
        Material m = ui.ctx->theme.regular;
        m.blur = std::max(m.blur, 4.0f);
        Glass g = Glass::make(r.rect, corner, m);
        s = ui.ctx->prepare_glass(id, g, !multi).surface();
        ui.painter().glass(g);
    }
    const Vec2 off = multi ? vec2(0.0f, e.scroll) : vec2(e.scroll, 0.0f);
    const Vec2 origin = inner.min - off;
    const bool caret_on =
        r.focused && (composing.has_value() || std::fmod(now - e.blink, 1.06) < 0.56);
    if (r.focused) {
        if (r.held) {
            // Dragging past the edge scrolls a little every frame.
            ui.ctx->request_repaint();
        } else if (!composing) {
            // Wake up for the next blink only.
            const double phase = std::fmod(now - e.blink, 1.06);
            const double next = phase < 0.56 ? 0.56 - phase : 1.06 - phase;
            ui.ctx->request_repaint_after(
                std::chrono::duration<double>(std::max(next, 0.001)));
        }
        const Vec2 c = origin + vec2(cx, cy);
        ui.ctx->ime_area = Rect{c, c + vec2(1.0f, ch)};
    }
    auto hint = ui.layout_text(hint_, st);
    const Rect old_clip = ui.clip;
    ui.clip =
        ui.clip.intersect(Rect{inner.min - vec2(2.0f, 2.0f), inner.max + vec2(2.0f, 2.0f)});
    const Color text_color = s.text_color();
    {
        Painter p = ui.painter();
        if (!composing && sa != sb && f > 0.01f) {
            for (const auto& [s0, s1, top, height] : spans(*l, sa, sb)) {
                const Rect sel{origin + vec2(s0, top), origin + vec2(s1, top + height)};
                p.fill(sel, 3.0f, accent.alpha(0.30f * f));
            }
        }
        if (composing) {
            for (const auto& [s0, s1, top, height] :
                 spans(*l, composing->first, composing->second)) {
                const float y = top + height - 2.0f;
                p.line(origin + vec2(s0, y), origin + vec2(s1, y), 1.4f,
                       text_color.fade(0.8f));
            }
        }
        if (shown.empty() && !composing) {
            p.text(origin, hint, s.tertiary_color());
        }
        p.text(origin, l, text_color);
        if (caret_on) {
            const Vec2 c = origin + vec2(cx, cy);
            p.fill(Rect{c + vec2(-1.0f, 1.0f), c + vec2(1.0f, ch - 1.0f)}, 1.0f, accent);
        }
    }
    ui.clip = old_clip;
    if (icon_) {
        const float y = multi ? r.rect.min.y + 11.0f + line * 0.5f : r.rect.center().y;
        const Color c = s.secondary_color();
        ui.painter().icon(vec2(r.rect.min.x + 22.0f, y), 16.0f, *icon_, c);
    }
    if (show_clear) {
        const Vec2 c = vec2(r.rect.max.x - 19.0f, r.rect.center().y);
        const Rect cr = Rect::from_center_size(c, vec2(20.0f, 20.0f));
        const Response x = ui.interact(id.with("clear"), cr, Sense::Click);
        if (Node* n = ui.access(x.id, Role::Button, cr)) {
            n->set_label("Clear text");
        }
        if (x.clicked) {
            detail::History clear_hist = ui.ctx->take<detail::History>(id.with("undo"));
            detail::record(clear_hist, detail::Kind::Other, *text_, e, now);
            text_->clear();
            clear_hist.known = std::string();
            ui.ctx->set(id.with("undo"), clear_hist);
            ui.ctx->set_focus(id);
        }
        if (x.hovered) {
            ui.ctx->cursor = Cursor::Pointer;
        }
        const Color bg = s.tertiary_color();
        const Color fg = s.darkness() > 0.5f ? Color::BLACK() : Color::WHITE();
        Painter p = ui.painter();
        p.fill(cr.shrink(1.5f), Corner::capsule(), bg);
        p.icon(c, 12.0f, Icon::Close, fg);
    }
    if (f > 0.01f) {
        ui.painter().stroke(
            r.rect.expand(2.0f), corner, 2.0f,
            accent.alpha(0.55f * std::clamp(f, 0.0f, 1.0f)));
    }
    const Role role = password_ ? Role::PasswordInput
                  : multi       ? Role::MultilineTextInput
                  : icon_ == Icon::Search ? Role::SearchInput
                                          : Role::TextInput;
    if (Node* n = ui.access(id, role, r.rect)) {
        n->set_label(std::string(hint_)).set_value(shown);
    }
    r.changed = before != *text_;
    return r;
}

// --- Ui conveniences (from text_edit.rs) ----------------------------------------

Response Ui::text_edit(std::string* text, std::string_view hint) {
    TextEdit field(text);
    field.set_hint(hint);
    return add(field);
}

Response Ui::search_field(std::string* text, std::string_view hint) {
    TextEdit field(text);
    field.set_hint(hint).search();
    return add(field);
}

}  // namespace fluido
