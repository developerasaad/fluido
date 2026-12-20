// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The text layout algorithm (IMPLEMENTATION.txt 10.1): strict UTF-8
// validation, ICU bidi logical runs and line breaks, coverage-based
// fallback segmentation, HarfBuzz shaping per segment, greedy width
// wrapping with cluster integrity, per-line UAX #9 level-2 visual
// reordering, caret/hit mapping from cluster spans and the explicit
// ellipsis policy. All positions are logical units.

#include "layout_assembly.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "font_database.hpp"
#include "font_face.hpp"
#include "shaper.hpp"
#include "unicode.hpp"

#include <fluido/foundation/error.hpp>
#include <fluido/text/text_system.hpp>

namespace fluido {

struct TextLayout::Impl {
    TextLayoutMetrics metrics{};
    std::vector<LineMetrics> lines;
    std::vector<GlyphPlacement> glyphs;
    std::uint32_t text_length = 0;
    TextDirectionFlag direction = TextDirectionFlag::Ltr;
    // Per line, the caret boundaries (byte, x) in ascending x order:
    // cluster left edges plus the line's logical start and end anchors.
    std::vector<std::vector<std::pair<std::uint32_t, float>>> carets;
};

namespace {

constexpr std::size_t kMaxTextBytes = 1U << 20; // 1 MiB shaping bound

// One glyph of the logical stream: the raster key fields plus cluster and
// shaping offsets.
struct GlyphItem {
    std::uint32_t glyph = 0;
    std::uint32_t cluster = 0; // absolute byte offset
    double advance = 0.0;
    double x_offset = 0.0;
    double y_offset = 0.0;
    std::uint8_t level = 0;
    FontId font{};
};

struct StreamItem {
    GlyphItem glyph;
};

// Decodes the code point starting at `i` in validated UTF-8 text.
char32_t code_point_at(std::string_view text, std::size_t i) noexcept {
    const unsigned char b0 = static_cast<unsigned char>(text[i]);
    if (b0 <= 0x7F) {
        return b0;
    }
    const unsigned char cont = 0x3FU;
    if ((b0 & 0xE0U) == 0xC0U) {
        return (char32_t(b0 & cont) << 6) |
               char32_t(static_cast<unsigned char>(text[i + 1]) & cont);
    }
    if ((b0 & 0xF0U) == 0xE0U) {
        return (char32_t(b0 & cont) << 12) |
               (char32_t(static_cast<unsigned char>(text[i + 1]) & cont) << 6) |
               char32_t(static_cast<unsigned char>(text[i + 2]) & cont);
    }
    return (char32_t(b0 & 0x07U) << 18) |
           (char32_t(static_cast<unsigned char>(text[i + 1]) & cont) << 12) |
           (char32_t(static_cast<unsigned char>(text[i + 2]) & cont) << 6) |
           char32_t(static_cast<unsigned char>(text[i + 3]) & cont);
}

// Whether the code point is horizontal whitespace a line-ending policy
// may drop from the line's drawn width.
bool is_drop_space(char32_t code_point) noexcept {
    switch (code_point) {
    case U' ':
    case U'\t':
    case U'\n':
    case U'\r':
    case 0x0B: // vertical tab
    case 0x0C: // form feed
        return true;
    default:
        return false;
    }
}

// A byte range with the face that shapes it.
struct FaceRange {
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    FontId font{};
};

// Splits [start, end) into sub-ranges shaped by faces covering their code
// points: the primary face first, then the ranked fallbacks. Ranges no
// face covers stay with the primary and render its missing-glyph mark.
std::vector<FaceRange> segment_by_coverage(
    std::string_view text, std::uint32_t start, std::uint32_t end,
    text::FontFace& primary, FontId primary_id,
    const std::vector<FontId>& fallbacks, text::FontDatabase& database) {
    constexpr std::size_t kPrimaryStage = static_cast<std::size_t>(-1);
    struct Work {
        std::uint32_t start;
        std::uint32_t end;
        std::size_t stage; // kPrimaryStage or the fallback index
    };
    std::vector<FaceRange> ranges;
    std::vector<Work> queue{{start, end, kPrimaryStage}};
    while (!queue.empty()) {
        const Work work = queue.back();
        queue.pop_back();
        if (work.start >= work.end) {
            continue;
        }
        text::FontFace* face = &primary;
        FontId face_id = primary_id;
        if (work.stage != kPrimaryStage && work.stage < fallbacks.size()) {
            text::FontFace* fallback =
                database.find(fallbacks[work.stage]);
            if (fallback != nullptr) {
                face = fallback;
                face_id = fallbacks[work.stage];
            }
        }
        std::vector<std::pair<std::uint32_t, std::uint32_t>> covered;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> uncovered;
        std::uint32_t run_start = work.start;
        bool run_covered =
            face->glyph_of(code_point_at(text, work.start)) != 0;
        std::uint32_t i = work.start;
        while (i < work.end) {
            const char32_t cp = code_point_at(text, i);
            std::uint32_t next = i + 1;
            while (next < work.end &&
                   (static_cast<unsigned char>(text[next]) & 0xC0U) ==
                       0x80U) {
                ++next;
            }
            const bool covered_here = face->glyph_of(cp) != 0;
            if (covered_here != run_covered) {
                (run_covered ? covered : uncovered).emplace_back(run_start, i);
                run_start = i;
                run_covered = covered_here;
            }
            i = next;
        }
        (run_covered ? covered : uncovered).emplace_back(run_start, work.end);
        for (const auto& [begin, finish] : covered) {
            if (finish > begin) {
                ranges.push_back(FaceRange{begin, finish, face_id});
            }
        }
        for (const auto& [begin, finish] : uncovered) {
            if (finish > begin) {
                if (work.stage == kPrimaryStage) {
                    queue.push_back(Work{begin, finish, 0});
                } else if (work.stage + 1 < fallbacks.size()) {
                    queue.push_back(Work{begin, finish, work.stage + 1});
                } else {
                    // Nothing covers this range; the primary face renders
                    // its missing-glyph mark.
                    ranges.push_back(FaceRange{begin, finish, primary_id});
                }
            }
        }
    }
    std::sort(ranges.begin(), ranges.end(),
              [](const FaceRange& a, const FaceRange& b) {
                  return a.start < b.start;
              });
    return ranges;
}

} // namespace

namespace text {

TextLayout LayoutFactory::build(
    std::shared_ptr<const TextLayout::Impl>&& payload) noexcept {
    return TextLayout(std::move(payload));
}

Result<TextLayout> LayoutFactory::assemble(std::string_view text,
                                           const TextStyle& style,
                                           const TextConstraints& constraints,
                                           TextDirectionFlag direction,
                                           FontDatabase& database) {
    if (text.size() > kMaxTextBytes) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextSystem::layout: text exceeds the 1 MiB shaping bound"));
    }
    const std::size_t invalid = utf8_invalid_offset(text);
    if (invalid != static_cast<std::size_t>(-1)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextSystem::layout: invalid UTF-8 at byte " +
                std::to_string(invalid)));
    }
    if (!constraints.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextSystem::layout: constraints must be finite, width >= 0"));
    }
    const float font_size = style.metrics().size;
    if (!(font_size > 0.0F) || !std::isfinite(font_size) ||
        !std::isfinite(style.metrics().line_height) ||
        style.metrics().line_height <= 0.0F) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextSystem::layout: style size and line height must be "
            "positive and finite"));
    }

    const bool mono = style.role() == TextRole::Monospace;
    const Result<FontId> primary_id =
        database.primary_face(mono, style.metrics().weight);
    if (!primary_id.has_value()) {
        return std::unexpected(primary_id.error());
    }
    text::FontFace* primary = database.find(*primary_id);
    if (primary == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "TextSystem::layout: the resolved face vanished"));
    }
    const std::uint32_t pixel_height = std::max<std::uint32_t>(
        1U, static_cast<std::uint32_t>(std::lround(font_size)));
    if (!primary->set_pixel_height(pixel_height)) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "TextSystem::layout: FreeType rejected the font size"));
    }
    const text::FaceMetrics raw = primary->metrics();
    const double units_per_px = double(font_size) / double(pixel_height);
    const double ascent = double(raw.ascender) / 64.0 * units_per_px;
    const double descent = -double(raw.descender) / 64.0 * units_per_px;
    const double nominal_line_height =
        std::max(double(style.metrics().line_height), ascent + descent);
    const double line_gap = nominal_line_height - (ascent + descent);

    auto result = std::make_unique<TextLayout::Impl>();
    result->direction = direction;
    result->text_length = static_cast<std::uint32_t>(text.size());

    // --- Segmentation: bidi runs x coverage --------------------------------
    const std::vector<BidiRun> bidi_runs = bidi_logical_runs(
        text, direction == TextDirectionFlag::Rtl ? ParagraphBase::Rtl
                                                  : ParagraphBase::Ltr);
    const std::vector<std::uint32_t> breaks = line_break_offsets(text);
    const std::vector<FontId>& fallbacks = database.fallback_faces();

    struct Segment {
        FaceRange range;
        std::vector<ShapedGlyph> glyphs;
        bool rtl = false;
        std::uint8_t level = 0;
    };
    std::vector<Segment> segments;
    for (const BidiRun& run : bidi_runs) {
        const std::vector<FaceRange> ranges = segment_by_coverage(
            text, run.start, run.end, *primary, *primary_id, fallbacks,
            database);
        for (const FaceRange& range : ranges) {
            Segment segment;
            segment.range = range;
            segment.rtl = run.is_rtl();
            segment.level = run.level;
            text::FontFace* face = database.find(range.font);
            if (face == nullptr) {
                return std::unexpected(Error(
                    ErrorCode::InvalidState,
                    "TextSystem::layout: fallback face vanished"));
            }
            if (!face->set_pixel_height(pixel_height)) {
                return std::unexpected(Error(
                    ErrorCode::NativeFailure,
                    "TextSystem::layout: FreeType rejected a fallback "
                    "font size"));
            }
            Result<std::vector<ShapedGlyph>> shaped = Shaper::shape(
                *face, text.substr(range.start, range.end - range.start),
                font_size, segment.rtl);
            if (!shaped.has_value()) {
                return std::unexpected(shaped.error());
            }
            for (const ShapedGlyph& glyph : *shaped) {
                ShapedGlyph absolute = glyph;
                absolute.cluster += range.start;
                segment.glyphs.push_back(absolute);
            }
            if (!segment.glyphs.empty()) {
                segments.push_back(std::move(segment));
            }
        }
    }

    // --- The logical stream ------------------------------------------------
    // Segments are logical-ordered; an RTL segment's glyphs come out of
    // HarfBuzz in visual order, so the logical stream walks them backward.
    std::vector<StreamItem> stream;
    for (const Segment& segment : segments) {
        if (segment.rtl) {
            for (std::size_t k = segment.glyphs.size(); k-- > 0;) {
                const ShapedGlyph& glyph = segment.glyphs[k];
                stream.push_back(
                    StreamItem{GlyphItem{glyph.glyph, glyph.cluster,
                                         glyph.advance, glyph.x_offset,
                                         glyph.y_offset, segment.level,
                                         segment.range.font}});
            }
        } else {
            for (const ShapedGlyph& glyph : segment.glyphs) {
                stream.push_back(
                    StreamItem{GlyphItem{glyph.glyph, glyph.cluster,
                                         glyph.advance, glyph.x_offset,
                                         glyph.y_offset, segment.level,
                                         segment.range.font}});
            }
        }
    }

    // --- Greedy line filling in logical order ------------------------------
    struct LineBuild {
        std::size_t begin = 0; // stream slice
        std::size_t end = 0;
        double drawn_width = 0.0;
        std::uint32_t text_start = 0;
        std::uint32_t text_end = 0;
        std::vector<StreamItem> items; // the slice's items (logical order)
    };
    std::vector<LineBuild> builds;
    if (stream.empty()) {
        LineBuild empty;
        empty.begin = empty.end = 0;
        empty.text_start = 0;
        empty.text_end = result->text_length;
        builds.push_back(std::move(empty));
    } else {
        std::size_t line_start = 0;
        std::size_t last_break = 0;
        bool has_break = false;
        double width = 0.0;
        for (std::size_t i = 0; i < stream.size(); ++i) {
            const StreamItem& item = stream[i];
            const bool first_of_cluster =
                i == 0 || stream[i - 1].glyph.cluster != item.glyph.cluster;
            const bool is_boundary =
                first_of_cluster &&
                std::binary_search(breaks.begin(), breaks.end(),
                                   item.glyph.cluster) &&
                item.glyph.cluster > stream[line_start].glyph.cluster;
            const bool forced = first_of_cluster && i > line_start &&
                                item.glyph.cluster > 0 &&
                                text[item.glyph.cluster - 1] == '\n';
            if ((is_boundary || forced) && i > line_start) {
                last_break = i;
                has_break = true;
            }
            width += item.glyph.advance;
            const bool overflows =
                constraints.max_width > 0.0F &&
                width > double(constraints.max_width);
            if ((overflows && has_break) || forced) {
                const std::size_t end = forced ? i : last_break;
                LineBuild line;
                line.begin = line_start;
                line.end = end;
                line.items.assign(stream.begin() +
                                      static_cast<std::ptrdiff_t>(line_start),
                                  stream.begin() +
                                      static_cast<std::ptrdiff_t>(end));
                double raw = 0.0;
                for (const StreamItem& kept : line.items) {
                    raw += kept.glyph.advance;
                }
                double drawn = raw;
                for (std::size_t k = line.items.size(); k-- > 0;) {
                    if (is_drop_space(code_point_at(
                            text, line.items[k].glyph.cluster))) {
                        drawn -= line.items[k].glyph.advance;
                    } else {
                        break;
                    }
                }
                line.drawn_width = std::max(0.0, drawn);
                line.text_start = stream[line_start].glyph.cluster;
                line.text_end = end < stream.size()
                                    ? stream[end].glyph.cluster
                                    : result->text_length;
                builds.push_back(std::move(line));
                width -= raw;
                line_start = end;
                last_break = 0;
                has_break = false;
            }
        }
        if (line_start < stream.size()) {
            LineBuild line;
            line.begin = line_start;
            line.end = stream.size();
            line.items.assign(stream.begin() +
                                  static_cast<std::ptrdiff_t>(line_start),
                              stream.end());
            double drawn = 0.0;
            for (const StreamItem& kept : line.items) {
                drawn += kept.glyph.advance;
            }
            for (std::size_t k = line.items.size(); k-- > 0;) {
                if (is_drop_space(code_point_at(
                        text, line.items[k].glyph.cluster))) {
                    drawn -= line.items[k].glyph.advance;
                } else {
                    break;
                }
            }
            line.drawn_width = std::max(0.0, drawn);
            line.text_start = stream[line_start].glyph.cluster;
            line.text_end = result->text_length;
            builds.push_back(std::move(line));
        }
    }

    // --- max_lines and the ellipsis policy -----------------------------------
    if (constraints.max_lines > 0 && builds.size() > constraints.max_lines) {
        builds.resize(constraints.max_lines);
        LineBuild& last = builds.back();
        if (last.text_end < result->text_length) {
            const Result<std::vector<ShapedGlyph>> ellipsis =
                Shaper::shape(*primary, "\xE2\x80\xA6", font_size, false);
            if (ellipsis.has_value() && !ellipsis->empty()) {
                const double ellipsis_advance = (*ellipsis)[0].advance;
                while (constraints.max_width > 0.0F &&
                       last.drawn_width + ellipsis_advance >
                           double(constraints.max_width) &&
                       !last.items.empty()) {
                    const std::uint32_t trailing_cluster =
                        last.items.back().glyph.cluster;
                    double removed = 0.0;
                    while (!last.items.empty() &&
                           last.items.back().glyph.cluster ==
                               trailing_cluster) {
                        removed += last.items.back().glyph.advance;
                        last.items.pop_back();
                    }
                    last.drawn_width =
                        std::max(0.0, last.drawn_width - removed);
                }
                if (!last.items.empty() ||
                    last.drawn_width + ellipsis_advance <=
                        double(constraints.max_width)) {
                    const std::uint32_t anchor =
                        last.items.empty()
                            ? last.text_start
                            : last.items.back().glyph.cluster;
                    StreamItem item;
                    item.glyph.glyph = (*ellipsis)[0].glyph;
                    item.glyph.cluster = anchor;
                    item.glyph.advance = ellipsis_advance;
                    item.glyph.level = 0;
                    item.glyph.font = *primary_id;
                    last.items.push_back(item);
                    last.drawn_width += ellipsis_advance;
                    last.text_end = result->text_length;
                }
            } else {
                last.text_end = result->text_length;
            }
        }
    }

    // --- Per-line placement in visual order ---------------------------------
    std::size_t glyph_index = 0;
    double max_width = 0.0;
    for (std::size_t line_number = 0; line_number < builds.size();
         ++line_number) {
        LineBuild& build = builds[line_number];
        const double baseline =
            double(line_number) * nominal_line_height + ascent;

        // Contiguous level blocks of the line's logical items.
        struct Block {
            std::size_t begin;
            std::size_t end;
            std::uint8_t level;
            bool rtl;
        };
        std::vector<Block> blocks;
        for (std::size_t i = 0; i < build.items.size();) {
            const std::uint8_t level = build.items[i].glyph.level;
            std::size_t j = i;
            while (j < build.items.size() &&
                   build.items[j].glyph.level == level) {
                ++j;
            }
            blocks.push_back(
                Block{i, j, level, (level & 1U) != 0U});
            i = j;
        }
        // UAX #9 L2: from the highest level down to the lowest odd level,
        // reverse each contiguous block run at or above that level.
        std::uint8_t max_level = 0;
        for (const Block& block : blocks) {
            max_level = std::max(max_level, block.level);
        }
        for (std::uint8_t level = max_level; level >= 1; --level) {
            std::size_t i = 0;
            while (i < blocks.size()) {
                if (blocks[i].level < level) {
                    ++i;
                    continue;
                }
                std::size_t j = i;
                while (j < blocks.size() && blocks[j].level >= level) {
                    ++j;
                }
                std::reverse(blocks.begin() +
                                 static_cast<std::ptrdiff_t>(i),
                             blocks.begin() +
                                 static_cast<std::ptrdiff_t>(j));
                i = j;
            }
        }
        // Within a block: LTR items keep logical order (already visual),
        // RTL items are walked backward (logical last = visually first).
        std::vector<const StreamItem*> visual;
        visual.reserve(build.items.size());
        for (const Block& block : blocks) {
            if (block.rtl) {
                for (std::size_t k = block.end; k-- > block.begin;) {
                    visual.push_back(&build.items[k]);
                }
            } else {
                for (std::size_t k = block.begin; k < block.end; ++k) {
                    visual.push_back(&build.items[k]);
                }
            }
        }

        LineMetrics metrics{};
        metrics.first_glyph = static_cast<std::uint32_t>(glyph_index);
        metrics.height = static_cast<float>(nominal_line_height);
        metrics.baseline = static_cast<float>(baseline);
        metrics.text_start = build.text_start;
        metrics.text_end = build.text_end;

        double x = 0.0;
        std::unordered_map<std::uint32_t, std::pair<double, double>> spans;
        for (const StreamItem* item : visual) {
            GlyphPlacement placed;
            placed.font = item->glyph.font;
            placed.glyph = item->glyph.glyph;
            placed.font_size = font_size;
            placed.position =
                Point{static_cast<float>(x + item->glyph.x_offset),
                      static_cast<float>(baseline + item->glyph.y_offset)};
            placed.cluster = item->glyph.cluster;
            result->glyphs.push_back(placed);
            const auto existing = spans.find(item->glyph.cluster);
            if (existing == spans.end()) {
                spans.emplace(item->glyph.cluster,
                              std::make_pair(x, x + item->glyph.advance));
            } else {
                existing->second.first =
                    std::min(existing->second.first, x);
                existing->second.second =
                    std::max(existing->second.second,
                             x + item->glyph.advance);
            }
            x += item->glyph.advance;
            ++glyph_index;
        }
        metrics.glyph_count =
            static_cast<std::uint32_t>(result->glyphs.size()) -
            metrics.first_glyph;
        metrics.width = static_cast<float>(build.drawn_width);

        // Caret boundaries: each cluster's left edge; the line's logical
        // anchors map to the base-direction edges.
        std::vector<std::pair<std::uint32_t, float>> carets;
        carets.reserve(spans.size() + 2);
        for (const auto& [cluster, span] : spans) {
            carets.emplace_back(cluster, static_cast<float>(span.first));
        }
        if (direction == TextDirectionFlag::Rtl) {
            carets.emplace_back(build.text_end, 0.0F);
            carets.emplace_back(build.text_start,
                                static_cast<float>(build.drawn_width));
        } else {
            carets.emplace_back(build.text_start, 0.0F);
            carets.emplace_back(build.text_end,
                                static_cast<float>(build.drawn_width));
        }
        std::sort(carets.begin(), carets.end(),
                  [](const std::pair<std::uint32_t, float>& a,
                     const std::pair<std::uint32_t, float>& b) {
                      return a.second < b.second;
                  });
        result->carets.push_back(std::move(carets));

        max_width = std::max(max_width, build.drawn_width);
        result->lines.push_back(metrics);
    }

    result->metrics.width = static_cast<float>(max_width);
    result->metrics.height =
        static_cast<float>(nominal_line_height *
                           static_cast<double>(result->lines.size()));
    result->metrics.ascent = static_cast<float>(ascent);
    result->metrics.descent = static_cast<float>(descent);
    result->metrics.line_gap = static_cast<float>(line_gap);
    return LayoutFactory::build(
        std::shared_ptr<const TextLayout::Impl>(std::move(result)));
}

} // namespace text

// --- TextLayout value plumbing ---------------------------------------------

TextLayout::TextLayout() = default;
TextLayout::TextLayout(std::shared_ptr<const Impl>&& payload) noexcept
    : impl_(std::move(payload)) {}
TextLayout::TextLayout(const TextLayout&) = default;
TextLayout& TextLayout::operator=(const TextLayout&) = default;
TextLayout::TextLayout(TextLayout&&) noexcept = default;
TextLayout& TextLayout::operator=(TextLayout&&) noexcept = default;
TextLayout::~TextLayout() = default;

bool TextLayout::is_valid() const noexcept {
    return impl_ != nullptr && !impl_->lines.empty();
}

const TextLayoutMetrics& TextLayout::metrics() const noexcept {
    static const TextLayoutMetrics kEmpty{};
    return impl_ != nullptr ? impl_->metrics : kEmpty;
}

std::uint32_t TextLayout::line_count() const noexcept {
    return impl_ != nullptr
               ? static_cast<std::uint32_t>(impl_->lines.size())
               : 0;
}

const LineMetrics& TextLayout::line(std::uint32_t index) const noexcept {
    static const LineMetrics kEmpty{};
    if (impl_ == nullptr || index >= impl_->lines.size()) {
        return kEmpty;
    }
    return impl_->lines[index];
}

const std::vector<GlyphPlacement>& TextLayout::glyphs() const noexcept {
    static const std::vector<GlyphPlacement> kEmpty;
    return impl_ != nullptr ? impl_->glyphs : kEmpty;
}

std::uint32_t TextLayout::text_length() const noexcept {
    return impl_ != nullptr ? impl_->text_length : 0;
}

TextCaret TextLayout::caret(std::uint32_t byte_offset) const noexcept {
    if (impl_ == nullptr || impl_->lines.empty()) {
        return TextCaret{};
    }
    const std::uint32_t clamped = std::min(
        byte_offset, impl_->text_length);
    // The line containing the offset: a boundary byte belongs to the line
    // it starts.
    std::size_t line_index = 0;
    for (std::size_t i = 0; i < impl_->lines.size(); ++i) {
        if (impl_->lines[i].text_start <= clamped) {
            line_index = i;
        }
    }
    for (; line_index + 1 < impl_->lines.size(); ++line_index) {
        // A byte exactly at a later line's start maps to that line.
        if (clamped == impl_->lines[line_index + 1].text_start) {
            continue;
        }
        break;
    }
    const auto& carets = impl_->carets[line_index];
    float best_x = carets.empty() ? 0.0F : carets.front().second;
    for (const auto& [boundary, x] : carets) {
        if (boundary == clamped) {
            return TextCaret{static_cast<std::uint32_t>(line_index), x};
        }
    }
    if (impl_->direction == TextDirectionFlag::Ltr) {
        // Boundaries ascend in byte with x: the caret sits just after the
        // largest boundary at or before the offset.
        for (const auto& [boundary, x] : carets) {
            if (boundary > clamped) {
                break;
            }
            best_x = x;
        }
    } else {
        // RTL: boundaries ascending in x carry descending bytes; the
        // caret sits at the first boundary at or after the offset.
        for (const auto& [boundary, x] : carets) {
            if (boundary >= clamped) {
                best_x = x;
                break;
            }
        }
    }
    return TextCaret{static_cast<std::uint32_t>(line_index), best_x};
}

std::uint32_t TextLayout::byte_at(const Point& point) const noexcept {
    if (impl_ == nullptr || impl_->lines.empty()) {
        return 0;
    }
    // The line whose vertical band contains the point (the last line for
    // points below the text); per line, the boundary nearest to x.
    const double line_height = double(impl_->metrics.height) /
                               double(impl_->lines.size());
    std::size_t line_index = point.y <= 0.0F
                                 ? 0
                                 : static_cast<std::size_t>(
                                       double(point.y) / line_height);
    line_index = std::min(line_index, impl_->lines.size() - 1);
    const auto& carets = impl_->carets[line_index];
    if (carets.empty()) {
        return impl_->lines[line_index].text_start;
    }
    const auto nearest = std::min_element(
        carets.begin(), carets.end(),
        [&](const std::pair<std::uint32_t, float>& a,
            const std::pair<std::uint32_t, float>& b) {
            return std::abs(double(a.second) - double(point.x)) <
                   std::abs(double(b.second) - double(point.x));
        });
    return nearest->first;
}

TextDirectionFlag TextLayout::direction() const noexcept {
    return impl_ != nullptr ? impl_->direction : TextDirectionFlag::Ltr;
}

FLUIDO_API bool operator==(const TextLayout& a,
                            const TextLayout& b) noexcept {
    // Equality is immutable-payload identity: equal inputs cache to one
    // payload, so the scene damage diff treats repeated draws of unchanged
    // text as equal and different payloads as different (conservative).
    return a.impl_ == b.impl_;
}

FLUIDO_API bool operator!=(const TextLayout& a,
                            const TextLayout& b) noexcept {
    return !(a == b);
}

} // namespace fluido
