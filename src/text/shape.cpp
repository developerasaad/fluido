#include "shape.hpp"

#include "font_system.hpp"
#include "utf8.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <vector>

#include <hb-ft.h>
#include <unicode/ubidi.h>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/ustring.h>

namespace fluido::text {

float ShapeWord::width(float font_size) const {
    float out = 0.0f;
    for (const ShapeGlyph& g : glyphs) {
        out += font_size * g.x_advance;
    }
    return out;
}

namespace {

constexpr float INF = std::numeric_limits<float>::infinity();

// Script tags used by the fallback lists (OpenType-style fourcc).
constexpr std::uint32_t script_tag(const char (&s)[5]) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(s[0])) << 24
         | static_cast<std::uint32_t>(static_cast<unsigned char>(s[1])) << 16
         | static_cast<std::uint32_t>(static_cast<unsigned char>(s[2])) << 8
         | static_cast<std::uint32_t>(static_cast<unsigned char>(s[3]));
}
constexpr std::uint32_t SCRIPT_LATN = script_tag("latn");
constexpr std::uint32_t SCRIPT_ZYYY = script_tag("zyyy");  // Common
constexpr std::uint32_t SCRIPT_ZINH = script_tag("zinh");  // Inherited

/// Bidi classes the L1 rule distinguishes, following adjust_levels.
enum class BClass { Other, Ignored, Separator, Whitespace };

BClass bidi_class_of(std::uint32_t cp) {
    const auto d = static_cast<UCharDirection>(u_getIntPropertyValue(cp, UCHAR_BIDI_CLASS));
    switch (d) {
        case U_RIGHT_TO_LEFT_EMBEDDING:
        case U_LEFT_TO_RIGHT_EMBEDDING:
        case U_RIGHT_TO_LEFT_OVERRIDE:
        case U_LEFT_TO_RIGHT_OVERRIDE:
        case U_POP_DIRECTIONAL_FORMAT:
        case U_BOUNDARY_NEUTRAL:
            return BClass::Ignored;
        case U_BLOCK_SEPARATOR:
        case U_SEGMENT_SEPARATOR:
            return BClass::Separator;
        case U_WHITE_SPACE_NEUTRAL:
        case U_LEFT_TO_RIGHT_ISOLATE:
        case U_RIGHT_TO_LEFT_ISOLATE:
        case U_FIRST_STRONG_ISOLATE:
        case U_POP_DIRECTIONAL_ISOLATE:
            return BClass::Whitespace;
        default:
            return BClass::Other;
    }
}

/// Per-byte bidi levels with the L1 whitespace reset, paragraph level auto
/// detected (default LTR), matching BidiInfo::new(text, None) plus
/// ShapeLine::build's adjust_levels.
std::vector<std::uint8_t> bidi_levels(std::string_view text) {
    std::vector<std::uint8_t> bytes(text.size(), 0);
    if (text.empty()) return bytes;

    // UTF-16 view with a map back to byte offsets.
    std::vector<char16_t> utf16;
    std::vector<std::uint32_t> unit_to_byte;
    utf16.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const auto [cp, len] = utf8::decode(text, i);
        const std::size_t before = utf16.size();
        if (cp <= 0xFFFF) {
            utf16.push_back(static_cast<char16_t>(cp));
        } else {
            const std::uint32_t v = cp - 0x10000;
            utf16.push_back(static_cast<char16_t>(0xD800 + (v >> 10)));
            utf16.push_back(static_cast<char16_t>(0xDC00 + (v & 0x3FF)));
        }
        for (std::size_t u = before; u < utf16.size(); ++u) {
            unit_to_byte.push_back(static_cast<std::uint32_t>(i));
        }
        i += len;
    }

    UErrorCode err = U_ZERO_ERROR;
    UBiDi* bidi = ubidi_openSized(static_cast<int>(utf16.size()), 0, &err);
    if (!bidi || U_FAILURE(err)) return bytes;
    std::uint8_t para_level = 0;
    ubidi_setPara(bidi, utf16.data(), static_cast<int>(utf16.size()), UBIDI_DEFAULT_LTR, nullptr, &err);
    if (U_SUCCESS(err)) {
        para_level = static_cast<std::uint8_t>(ubidi_getParaLevel(bidi) & 1);
        const UBiDiLevel* levels = ubidi_getLevels(bidi, &err);
        if (U_SUCCESS(err) && levels) {
            for (std::size_t u = 0; u < utf16.size(); ++u) {
                bytes[unit_to_byte[u]] = static_cast<std::uint8_t>(levels[u]);
            }
        }
    }
    ubidi_close(bidi);

    // L1: trailing whitespace and whitespace before separators take the
    // paragraph level; X9-ignored characters keep it simple.
    std::optional<std::size_t> reset_from = 0;
    std::optional<std::size_t> reset_to;
    for (std::size_t i = 0; i < text.size();) {
        const auto [cp, len] = utf8::decode(text, i);
        switch (bidi_class_of(cp)) {
            case BClass::Ignored:
                break;
            case BClass::Separator:
                if (!reset_to) reset_to = i + len;
                if (!reset_from) reset_from = i;
                break;
            case BClass::Whitespace:
                if (!reset_from) reset_from = i;
                break;
            case BClass::Other:
                reset_from = std::nullopt;
                break;
        }
        if (reset_from && reset_to) {
            for (std::size_t k = *reset_from; k < *reset_to && k < bytes.size(); ++k) {
                bytes[k] = para_level;
            }
            reset_from = std::nullopt;
            reset_to = std::nullopt;
        }
        i += len;
    }
    if (reset_from) {
        for (std::size_t k = *reset_from; k < bytes.size(); ++k) {
            bytes[k] = para_level;
        }
    }
    return bytes;
}

/// Break opportunities (UAX #14) as byte offsets, ending with text.size().
std::vector<std::size_t> line_breaks(std::string_view text) {
    std::vector<std::size_t> out;
    if (text.empty()) return out;
    std::vector<char16_t> utf16;
    std::vector<std::uint32_t> unit_to_byte;
    for (std::size_t i = 0; i < text.size();) {
        const auto [cp, len] = utf8::decode(text, i);
        const std::size_t before = utf16.size();
        if (cp <= 0xFFFF) {
            utf16.push_back(static_cast<char16_t>(cp));
        } else {
            const std::uint32_t v = cp - 0x10000;
            utf16.push_back(static_cast<char16_t>(0xD800 + (v >> 10)));
            utf16.push_back(static_cast<char16_t>(0xDC00 + (v & 0x3FF)));
        }
        for (std::size_t u = before; u < utf16.size(); ++u) {
            unit_to_byte.push_back(static_cast<std::uint32_t>(i));
        }
        i += len;
    }
    UErrorCode err = U_ZERO_ERROR;
    UBreakIterator* it =
        ubrk_open(UBRK_LINE, "en_US", utf16.data(), static_cast<int>(utf16.size()), &err);
    if (!it || U_FAILURE(err)) {
        out.push_back(text.size());
        return out;
    }
    for (int32_t b = ubrk_next(it); b != UBRK_DONE; b = ubrk_next(it)) {
        out.push_back(
            b >= static_cast<int32_t>(utf16.size())
                ? text.size()
                : unit_to_byte[static_cast<std::size_t>(b)]);
    }
    ubrk_close(it);
    if (out.empty() || out.back() != text.size()) {
        out.push_back(text.size());
    }
    return out;
}

bool is_whitespace_cp(std::uint32_t cp) {
    // Rust char::is_whitespace: White_Space property.
    return u_isUWhiteSpace(cp) != 0;
}

bool is_ascii_punct(std::uint32_t cp) {
    return cp < 0x80
        && (cp == 0x21 || cp == 0x22 || cp == 0x23 || cp == 0x25 || cp == 0x26 || cp == 0x27
            || cp == 0x28 || cp == 0x29 || cp == 0x2A || cp == 0x2B || cp == 0x2C || cp == 0x2D
            || cp == 0x2E || cp == 0x2F || (cp >= 0x3A && cp <= 0x40) || (cp >= 0x5B && cp <= 0x60)
            || (cp >= 0x7B && cp <= 0x7E));
}

}  // namespace

// --- Shaper ------------------------------------------------------------------

void Shaper::shape_run(
    std::vector<ShapeGlyph>& glyphs,
    std::string_view text,
    std::size_t start_run,
    std::size_t end_run,
    bool span_rtl,
    std::string_view family,
    std::uint16_t weight) {
    const std::string_view run = text.substr(start_run, end_run - start_run);

    // Scripts of the run, skipping Common, Inherited, Latin and Unknown.
    std::vector<std::uint32_t> scripts;
    for (std::size_t i = 0; i < run.size();) {
        const auto [cp, len] = utf8::decode(run, i);
        const std::uint32_t script = script_of(cp);
        if (script != 0 && script != SCRIPT_LATN && script != SCRIPT_ZYYY
            && script != SCRIPT_ZINH) {
            if (std::find(scripts.begin(), scripts.end(), script) == scripts.end()) {
                scripts.push_back(script);
            }
        }
        i += len;
    }

    // The fallback chain: default family, script families, common families,
    // then every face in weight order.
    const std::vector<MatchKey>& keys = db.match_keys(family, weight);
    std::vector<std::uint32_t> chain;
    const auto push_unique = [&](std::uint32_t id) {
        if (id && std::find(chain.begin(), chain.end(), id) == chain.end()) {
            chain.push_back(id);
        }
    };
    for (const MatchKey& k : keys) {
        if ((k.weight_diff == 0 || k.variable_match) && db.face_has_family(k.id, family)) {
            push_unique(k.id);
            break;
        }
    }
    for (std::uint32_t script : scripts) {
        for (const std::string_view fam : FontDatabase::script_fallback(script)) {
            for (const MatchKey& k : keys) {
                if ((k.weight_diff == 0 || k.variable_match) && db.face_has_family(k.id, fam)) {
                    push_unique(k.id);
                    break;
                }
            }
        }
    }
    for (const std::string_view fam : FontDatabase::common_fallback()) {
        for (const MatchKey& k : keys) {
            if ((k.weight_diff == 0 || k.variable_match) && db.face_has_family(k.id, fam)) {
                push_unique(k.id);
                break;
            }
        }
    }
    if (chain.empty()) {
        for (const MatchKey& k : keys) {
            push_unique(k.id);
        }
    }
    if (chain.empty()) return;

    std::vector<std::size_t> missing;
    if (Face* first = db.face(chain[0])) {
        glyphs = shape_fallback(chain[0], first, run, start_run, span_rtl, weight, missing);
    } else {
        return;
    }
    for (std::size_t ci = 1; ci < chain.size() && !missing.empty(); ++ci) {
        Face* fb = db.face(chain[ci]);
        if (!fb) continue;
        std::vector<std::size_t> fb_missing;
        std::vector<ShapeGlyph> fb_glyphs =
            shape_fallback(chain[ci], fb, run, start_run, span_rtl, weight, fb_missing);
        std::size_t i = 0;
        while (i < fb_glyphs.size()) {
            const std::size_t start = fb_glyphs[i].start;
            const std::size_t end = fb_glyphs[i].end;
            const bool was_missing =
                std::find(missing.begin(), missing.end(), start) != missing.end();
            const bool fb_also_missing =
                std::find(fb_missing.begin(), fb_missing.end(), start) != fb_missing.end();
            if (!was_missing || fb_also_missing) {
                ++i;
                continue;
            }
            missing.erase(
                std::remove_if(
                    missing.begin(),
                    missing.end(),
                    [&](std::size_t m) { return m >= start && m < end; }),
                missing.end());
            std::size_t at = 0;
            while (at < glyphs.size() && !(glyphs[at].start >= start && glyphs[at].end <= end)) {
                ++at;
            }
            while (at < glyphs.size() && glyphs[at].start >= start && glyphs[at].end <= end) {
                glyphs.erase(glyphs.begin() + static_cast<std::ptrdiff_t>(at));
            }
            while (i < fb_glyphs.size() && fb_glyphs[i].start >= start && fb_glyphs[i].end <= end) {
                glyphs.insert(glyphs.begin() + static_cast<std::ptrdiff_t>(at), fb_glyphs[i]);
                ++at;
                ++i;
            }
        }
    }
}

std::vector<ShapeGlyph> Shaper::shape_fallback(
    std::uint32_t face_id,
    Face* face,
    std::string_view run,
    std::size_t run_start,
    bool span_rtl,
    std::uint16_t weight,
    std::vector<std::size_t>& missing) {
    std::vector<ShapeGlyph> glyphs;
    std::string replaced;
    std::string_view text = run;
    if (run.find('\t') != std::string_view::npos) {
        replaced.reserve(run.size());
        for (char c : run) {
            replaced.push_back(c == '\t' ? ' ' : c);
        }
        text = replaced;
    }

    hb_buffer_t* buffer = hb_buffer_create();
    hb_buffer_set_direction(buffer, span_rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    hb_buffer_add_utf8(
        buffer, text.data(), static_cast<int>(text.size()), 0, static_cast<int>(text.size()));
    hb_buffer_guess_segment_properties(buffer);
    hb_buffer_set_cluster_level(buffer, HB_BUFFER_CLUSTER_LEVEL_MONOTONE_GRAPHEMES);
    hb_shape(face->hb, buffer, nullptr, 0);

    const std::size_t count = static_cast<std::size_t>(hb_buffer_get_length(buffer));
    const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buffer, nullptr);
    const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buffer, nullptr);
    glyphs.reserve(count);
    const float upem = static_cast<float>(face->ft->units_per_EM);
    for (std::size_t i = 0; i < count; ++i) {
        ShapeGlyph g;
        g.start = run_start + infos[i].cluster;
        g.end = run_start + text.size();
        if (infos[i].codepoint == 0) {
            missing.push_back(g.start);
        }
        g.x_advance = static_cast<float>(positions[i].x_advance) / upem;
        g.y_advance = static_cast<float>(positions[i].y_advance) / upem;
        g.x_offset = static_cast<float>(positions[i].x_offset) / upem;
        g.y_offset = static_cast<float>(positions[i].y_offset) / upem;
        g.ascent = face->ascent;
        g.descent = face->descent;
        g.face = face_id;
        g.weight = weight;
        g.glyph = static_cast<std::uint16_t>(infos[i].codepoint);
        glyphs.push_back(g);
    }
    hb_buffer_destroy(buffer);

    // Cluster ends: same-start clusters share theirs; otherwise the next
    // cluster's start, walking from the far end.
    if (span_rtl) {
        for (std::size_t i = 1; i < glyphs.size(); ++i) {
            const std::size_t next_start = glyphs[i - 1].start;
            const std::size_t next_end = glyphs[i - 1].end;
            glyphs[i].end = glyphs[i].start == next_start ? next_end : next_start;
        }
    } else if (!glyphs.empty()) {
        for (std::size_t i = glyphs.size() - 1; i-- > 0;) {
            const std::size_t next_start = glyphs[i + 1].start;
            const std::size_t next_end = glyphs[i + 1].end;
            glyphs[i].end = glyphs[i].start == next_start ? next_end : next_start;
        }
    }
    return glyphs;
}

bool Shaper::ligature_probe(
    std::uint32_t before_cp,
    std::uint32_t after_cp,
    std::string_view family,
    std::uint16_t weight) {
    const std::vector<MatchKey>& keys = db.match_keys(family, weight);
    Face* face = nullptr;
    for (const MatchKey& k : keys) {
        if ((k.weight_diff == 0 || k.variable_match) && db.face_has_family(k.id, family)) {
            face = db.face(k.id);
            break;
        }
    }
    if (!face) return false;
    char utf8[8];
    const std::size_t n1 = utf8::encode(before_cp, utf8);
    const std::size_t n2 = utf8::encode(after_cp, utf8 + n1);
    hb_buffer_t* buffer = hb_buffer_create();
    hb_buffer_add_utf8(
        buffer, utf8, static_cast<int>(n1 + n2), 0, static_cast<int>(n1 + n2));
    hb_buffer_guess_segment_properties(buffer);
    hb_shape(face->hb, buffer, nullptr, 0);
    const std::size_t count = static_cast<std::size_t>(hb_buffer_get_length(buffer));
    const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buffer, nullptr);
    bool merge = false;
    if (count < 2) {
        merge = true;
    } else if (count == 2) {
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint32_t cp = i == 0 ? before_cp : after_cp;
            if (infos[i].codepoint != FT_Get_Char_Index(face->ft, cp)) {
                merge = true;
                break;
            }
        }
    }
    hb_buffer_destroy(buffer);
    return merge;
}

std::vector<ShapeSpan> Shaper::build_spans(
    std::string_view text,
    std::string_view family,
    std::uint16_t weight) {
    std::vector<ShapeSpan> spans;
    if (text.empty()) return spans;
    const std::vector<std::uint8_t> levels = bidi_levels(text);

    const auto push_span = [&](std::size_t s, std::size_t e, std::uint8_t lvl) {
        ShapeSpan span;
        span.level = lvl;
        const std::string_view sub = text.substr(s, e - s);
        const bool rtl = (lvl & 1) != 0;
        const std::vector<std::size_t> breaks = line_breaks(sub);
        std::size_t start_word = 0;
        for (std::size_t end_lb : breaks) {
            // Keep coding ligatures like "|>" together.
            bool skip_break = false;
            if (end_lb > 0 && end_lb < sub.size()) {
                const auto [pre, pre_at] = utf8::decode_before(sub, end_lb);
                const auto [post, post_len] = utf8::decode(sub, end_lb);
                (void)post_len;
                if (is_ascii_punct(pre) && is_ascii_punct(post)) {
                    skip_break = ligature_probe(pre, post, family, weight);
                }
            }
            if (skip_break) continue;

            // Trailing whitespace of the segment becomes blank words, one
            // per whitespace character.
            std::size_t start_lb = end_lb;
            for (std::size_t at = end_lb; at > start_word;) {
                const auto [cp, cp_at] = utf8::decode_before(sub, at);
                if (is_whitespace_cp(cp)) {
                    start_lb = cp_at;
                    at = cp_at;
                } else {
                    break;
                }
            }
            if (start_word < start_lb) {
                ShapeWord word;
                word.blank = false;
                shape_run(word.glyphs, text, s + start_word, s + start_lb, rtl, family, weight);
                span.words.push_back(std::move(word));
            }
            for (std::size_t at = start_lb; at < end_lb;) {
                const auto [cp, len] = utf8::decode(sub, at);
                (void)cp;
                ShapeWord word;
                word.blank = true;
                shape_run(word.glyphs, text, s + at, s + at + len, rtl, family, weight);
                span.words.push_back(std::move(word));
                at += len;
            }
            start_word = end_lb;
        }
        spans.push_back(std::move(span));
    };

    std::size_t start = 0;
    std::uint8_t level = levels[0];
    for (std::size_t i = 1; i < text.size(); ++i) {
        if (levels[i] != level) {
            push_span(start, i, level);
            start = i;
            level = levels[i];
        }
    }
    push_span(start, text.size(), level);
    return spans;
}

// --- Word fitting --------------------------------------------------------------

namespace {

struct WordGlyphPos {
    std::size_t word = 0;
    std::size_t glyph = 0;
};

struct VlRange {
    std::size_t span = 0;
    WordGlyphPos start;
    WordGlyphPos end;
    std::uint8_t level = 0;
};

struct VisualLine {
    std::vector<VlRange> ranges;
    float w = 0.0f;
    std::uint32_t spaces = 0;
};

}  // namespace

std::vector<LayoutLine> Shaper::layout_spans(
    const std::vector<ShapeSpan>& spans,
    bool rtl,
    float font_size,
    std::optional<float> width_opt,
    Wrap wrap,
    std::optional<LayoutAlign> align_opt) {
    std::vector<VisualLine> visual_lines;
    VisualLine current;

    const auto add_to = [&](
                            VisualLine& vl,
                            std::size_t span_index,
                            WordGlyphPos start,
                            WordGlyphPos end,
                            float width,
                            std::uint32_t blanks) {
        if (end.word == start.word && end.glyph == start.glyph) return;
        vl.ranges.push_back(VlRange{span_index, start, end, spans[span_index].level});
        vl.w += width;
        vl.spaces += blanks;
    };

    if (wrap == Wrap::None) {
        for (std::size_t s = 0; s < spans.size(); ++s) {
            float w = 0.0f;
            std::uint32_t blanks = 0;
            for (const ShapeWord& word : spans[s].words) {
                w += word.width(font_size);
                if (word.blank) ++blanks;
            }
            add_to(
                current, s, WordGlyphPos{0, 0},
                WordGlyphPos{spans[s].words.size(), 0}, w, blanks);
        }
        if (!current.ranges.empty()) visual_lines.push_back(std::move(current));
    } else {
        const float max_width = width_opt.value_or(INF);
        for (std::size_t span_index = 0; span_index < spans.size(); ++span_index) {
            const ShapeSpan& span = spans[span_index];
            const bool span_rtl = (span.level & 1) != 0;
            const bool congruent = rtl == span_rtl;
            const std::size_t words = span.words.size();

            float word_range_width = 0.0f;
            float width_before_last_blank = 0.0f;
            std::uint32_t number_of_blanks = 0;
            WordGlyphPos fitting_start{0, 0};

            if (!congruent) {
                fitting_start = WordGlyphPos{words, 0};
                for (std::size_t ri = words; ri-- > 0;) {
                    const ShapeWord& word = span.words[ri];
                    const float word_width = word.width(font_size);
                    const bool fits = current.w + (word_range_width + word_width) <= max_width;
                    const bool blank_fits =
                        word.blank && (current.w + word_range_width) <= max_width;
                    if (fits || blank_fits) {
                        if (word.blank) {
                            ++number_of_blanks;
                            width_before_last_blank = word_range_width;
                        }
                        word_range_width += word_width;
                    } else if (wrap == Wrap::WordOrGlyph && word_width > max_width) {
                        // A word too wide for a line of its own: wrap by
                        // glyph after committing what came before.
                        if (word_range_width > 0.0f) {
                            add_to(
                                current, span_index, WordGlyphPos{ri + 1, 0}, fitting_start,
                                word_range_width, number_of_blanks);
                            visual_lines.push_back(std::move(current));
                            current = VisualLine{};
                            number_of_blanks = 0;
                            word_range_width = 0.0f;
                            fitting_start = WordGlyphPos{ri, 0};
                        }
                        for (std::size_t gi = word.glyphs.size(); gi-- > 0;) {
                            const float glyph_width = word.glyphs[gi].width(font_size);
                            if (current.w + (word_range_width + glyph_width) <= max_width) {
                                word_range_width += glyph_width;
                            } else {
                                add_to(
                                    current, span_index, WordGlyphPos{ri, gi + 1}, fitting_start,
                                    word_range_width, number_of_blanks);
                                visual_lines.push_back(std::move(current));
                                current = VisualLine{};
                                number_of_blanks = 0;
                                word_range_width = glyph_width;
                                fitting_start = WordGlyphPos{ri, gi + 1};
                            }
                        }
                    } else {
                        if (word_range_width > 0.0f) {
                            const ShapeWord* previous =
                                ri + 1 < words ? &span.words[ri + 1] : nullptr;
                            const bool trailing_blank = previous && previous->blank;
                            if (trailing_blank) {
                                number_of_blanks =
                                    number_of_blanks > 0 ? number_of_blanks - 1 : 0;
                                add_to(
                                    current, span_index, WordGlyphPos{ri + 2, 0}, fitting_start,
                                    width_before_last_blank, number_of_blanks);
                            } else {
                                add_to(
                                    current, span_index, WordGlyphPos{ri + 1, 0}, fitting_start,
                                    word_range_width, number_of_blanks);
                            }
                        }
                        if (!current.ranges.empty()) {
                            visual_lines.push_back(std::move(current));
                            current = VisualLine{};
                            number_of_blanks = 0;
                        }
                        if (word.blank) {
                            word_range_width = 0.0f;
                            fitting_start = WordGlyphPos{ri, 0};
                        } else {
                            word_range_width = word_width;
                            fitting_start = WordGlyphPos{ri + 1, 0};
                        }
                    }
                }
                add_to(
                    current, span_index, WordGlyphPos{0, 0}, fitting_start, word_range_width,
                    number_of_blanks);
            } else {
                fitting_start = WordGlyphPos{0, 0};
                for (std::size_t i = 0; i < words; ++i) {
                    const ShapeWord& word = span.words[i];
                    const float word_width = word.width(font_size);
                    const bool fits = current.w + (word_range_width + word_width) <= max_width;
                    const bool blank_fits =
                        word.blank && (current.w + word_range_width) <= max_width;
                    if (fits || blank_fits) {
                        if (word.blank) {
                            ++number_of_blanks;
                            width_before_last_blank = word_range_width;
                        }
                        word_range_width += word_width;
                    } else if (wrap == Wrap::WordOrGlyph && word_width > max_width) {
                        if (word_range_width > 0.0f) {
                            add_to(
                                current, span_index, fitting_start, WordGlyphPos{i, 0},
                                word_range_width, number_of_blanks);
                            visual_lines.push_back(std::move(current));
                            current = VisualLine{};
                            number_of_blanks = 0;
                            word_range_width = 0.0f;
                            fitting_start = WordGlyphPos{i, 0};
                        }
                        for (std::size_t gi = 0; gi < word.glyphs.size(); ++gi) {
                            const float glyph_width = word.glyphs[gi].width(font_size);
                            if (current.w + (word_range_width + glyph_width) <= max_width) {
                                word_range_width += glyph_width;
                            } else {
                                add_to(
                                    current, span_index, fitting_start, WordGlyphPos{i, gi},
                                    word_range_width, number_of_blanks);
                                visual_lines.push_back(std::move(current));
                                current = VisualLine{};
                                number_of_blanks = 0;
                                word_range_width = glyph_width;
                                fitting_start = WordGlyphPos{i, gi};
                            }
                        }
                    } else {
                        if (word_range_width > 0.0f) {
                            const bool trailing_blank = i > 0 && span.words[i - 1].blank;
                            if (trailing_blank) {
                                number_of_blanks =
                                    number_of_blanks > 0 ? number_of_blanks - 1 : 0;
                                add_to(
                                    current, span_index, fitting_start, WordGlyphPos{i - 1, 0},
                                    width_before_last_blank, number_of_blanks);
                            } else {
                                add_to(
                                    current, span_index, fitting_start, WordGlyphPos{i, 0},
                                    word_range_width, number_of_blanks);
                            }
                        }
                        if (!current.ranges.empty()) {
                            visual_lines.push_back(std::move(current));
                            current = VisualLine{};
                            number_of_blanks = 0;
                        }
                        if (word.blank) {
                            word_range_width = 0.0f;
                            fitting_start = WordGlyphPos{i + 1, 0};
                        } else {
                            word_range_width = word_width;
                            fitting_start = WordGlyphPos{i, 0};
                        }
                    }
                }
                add_to(
                    current, span_index, fitting_start, WordGlyphPos{words, 0}, word_range_width,
                    number_of_blanks);
            }
        }
        if (!current.ranges.empty()) {
            visual_lines.push_back(std::move(current));
        }
    }

    // --- Visual lines to layout lines ----------------------------------------
    std::vector<LayoutLine> lines;
    if (visual_lines.empty()) {
        lines.emplace_back();
        return lines;
    }
    const LayoutAlign align =
        align_opt.value_or(rtl ? LayoutAlign::Right : LayoutAlign::Left);
    float line_width = width_opt.value_or(0.0f);
    if (!width_opt) {
        for (const VisualLine& vl : visual_lines) {
            line_width = std::max(line_width, vl.w);
        }
    }
    const float start_x = rtl ? line_width : 0.0f;

    for (const VisualLine& vl : visual_lines) {
        if (vl.ranges.empty()) continue;

        // L2 reorder of the ranges.
        std::vector<std::size_t> order(vl.ranges.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::uint8_t max_level = 0;
        std::uint8_t min_level = 255;
        for (const VlRange& r : vl.ranges) {
            max_level = std::max(max_level, r.level);
            min_level = std::min(min_level, r.level);
        }
        if (min_level % 2 == 0) ++min_level;
        while (max_level >= min_level) {
            std::size_t s = 0;
            while (s < order.size()) {
                if (vl.ranges[order[s]].level < max_level) {
                    ++s;
                    continue;
                }
                std::size_t e = s + 1;
                while (e < order.size() && vl.ranges[order[e]].level >= max_level) ++e;
                std::reverse(
                    order.begin() + static_cast<std::ptrdiff_t>(s),
                    order.begin() + static_cast<std::ptrdiff_t>(e));
                s = e;
            }
            --max_level;
        }

        LayoutLine line;
        float x = start_x;
        float y = 0.0f;
        const float slack = line_width > vl.w ? line_width - vl.w : 0.0f;
        float correction = 0.0f;
        switch (align) {
            case LayoutAlign::Left: correction = rtl ? slack : 0.0f; break;
            case LayoutAlign::Right: correction = rtl ? 0.0f : slack; break;
            case LayoutAlign::Center: correction = slack * 0.5f; break;
        }
        x += rtl ? -correction : correction;

        const auto process_range = [&](std::size_t index) {
            const VlRange& r = vl.ranges[index];
            const ShapeSpan& span = spans[r.span];
            const std::size_t word_end = r.end.word + (r.end.glyph != 0 ? 1 : 0);
            for (std::size_t wi = r.start.word; wi < word_end && wi < span.words.size(); ++wi) {
                const ShapeWord& word = span.words[wi];
                std::size_t gs = 0;
                std::size_t ge = word.glyphs.size();
                if (wi == r.start.word) gs = r.start.glyph;
                if (wi == r.end.word) {
                    if (r.end.glyph != 0) {
                        ge = r.end.glyph;
                    } else if (wi != r.start.word) {
                        ge = word.glyphs.size();
                    }
                }
                for (std::size_t gi = gs; gi < ge && gi < word.glyphs.size(); ++gi) {
                    const ShapeGlyph& glyph = word.glyphs[gi];
                    const float x_advance = glyph.width(font_size);
                    if (rtl) x -= x_advance;
                    LayoutGlyph lg;
                    lg.start = glyph.start;
                    lg.end = glyph.end;
                    lg.font_size = font_size;
                    lg.face = glyph.face;
                    lg.glyph = glyph.glyph;
                    lg.weight = glyph.weight;
                    lg.x = x;
                    lg.y = y;
                    lg.w = x_advance;
                    lg.level = r.level;
                    lg.x_offset = glyph.x_offset;
                    lg.y_offset = glyph.y_offset;
                    line.glyphs.push_back(lg);
                    if (!rtl) x += x_advance;
                    y += font_size * glyph.y_advance;
                    line.max_ascent =
                        std::max(line.max_ascent, font_size * glyph.ascent);
                    line.max_descent =
                        std::max(line.max_descent, font_size * glyph.descent);
                }
            }
        };

        if (rtl) {
            for (auto it = order.rbegin(); it != order.rend(); ++it) {
                process_range(*it);
            }
        } else {
            for (std::size_t index : order) {
                process_range(index);
            }
        }
        line.w = vl.w;
        lines.push_back(std::move(line));
    }
    return lines;
}

std::vector<LayoutLine> Shaper::layout_paragraph(const ShapeRequest& request) {
    const std::vector<std::uint8_t> levels = bidi_levels(request.text);
    const bool rtl = !levels.empty() && (levels[0] & 1) != 0;
    const std::vector<ShapeSpan> spans =
        build_spans(request.text, request.family, request.weight);
    return layout_spans(
        spans, rtl, request.font_size, request.width, request.wrap, request.align);
}

}  // namespace fluido::text
