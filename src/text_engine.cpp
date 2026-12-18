#include <fluido/text.hpp>

#include "text/shape.hpp"
#include "text/utf8.hpp"

#include <cmath>
#include <cstring>
#include <functional>
#include <unordered_map>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_IMAGE_H

namespace fluido {

namespace {

using text::LayoutGlyph;
using text::LayoutLine;

/// Port of cosmic-text's SubpixelBin: quarter-pixel bins with the carry
/// into the integer part.
struct SubpixelBin {
    enum Bin : std::uint8_t { Zero, One, Two, Three };

    static std::pair<std::int32_t, Bin> make(float pos) {
        const std::int32_t trunc = static_cast<std::int32_t>(pos);
        const float fract = pos - static_cast<float>(trunc);
        if (std::signbit(pos)) {
            if (fract > -0.125f) return {trunc, Zero};
            if (fract > -0.375f) return {trunc - 1, Three};
            if (fract > -0.625f) return {trunc - 1, Two};
            if (fract > -0.875f) return {trunc - 1, One};
            return {trunc - 1, Zero};
        }
        if (fract < 0.125f) return {trunc, Zero};
        if (fract < 0.375f) return {trunc, One};
        if (fract < 0.625f) return {trunc, Two};
        if (fract < 0.875f) return {trunc, Three};
        return {trunc + 1, Zero};
    }

    static float as_float(Bin b) {
        switch (b) {
            case One: return 0.25f;
            case Two: return 0.5f;
            case Three: return 0.75f;
            default: return 0.0f;
        }
    }
};

std::uint32_t float_bits(float v) {
    std::uint32_t b;
    std::memcpy(&b, &v, 4);
    return b;
}

/// Key of a rasterized glyph or icon in the atlas, mirroring
/// cosmic-text's CacheKey plus the icon key of the upstream TextEngine.
struct AtlasKey {
    bool icon = false;
    // Glyph fields.
    std::uint32_t face = 0;
    std::uint16_t glyph = 0;
    std::uint32_t font_size_bits = 0;
    std::uint8_t x_bin = 0;
    std::uint8_t y_bin = 0;
    std::uint16_t weight = 400;
    std::uint32_t flags = 0;
    // Icon fields.
    Icon icon_kind = Icon::Check;
    std::uint32_t icon_px = 0;

    bool operator==(const AtlasKey& o) const {
        return icon == o.icon && face == o.face && glyph == o.glyph
            && font_size_bits == o.font_size_bits && x_bin == o.x_bin && y_bin == o.y_bin
            && weight == o.weight && flags == o.flags && icon_kind == o.icon_kind
            && icon_px == o.icon_px;
    }
};

struct AtlasKeyHash {
    std::size_t operator()(const AtlasKey& k) const {
        std::size_t h = 1469598103934665603ull;
        const auto mix = [&](const void* data, std::size_t len) {
            const auto* p = static_cast<const unsigned char*>(data);
            for (std::size_t i = 0; i < len; ++i) {
                h = (h ^ p[i]) * 1099511628211ull;
            }
        };
        mix(&k.icon, sizeof(k.icon));
        mix(&k.face, sizeof(k.face));
        mix(&k.glyph, sizeof(k.glyph));
        mix(&k.font_size_bits, sizeof(k.font_size_bits));
        mix(&k.x_bin, sizeof(k.x_bin));
        mix(&k.y_bin, sizeof(k.y_bin));
        mix(&k.weight, sizeof(k.weight));
        mix(&k.flags, sizeof(k.flags));
        mix(&k.icon_kind, sizeof(k.icon_kind));
        mix(&k.icon_px, sizeof(k.icon_px));
        return h;
    }
};

/// The shelf allocator of the upstream TextEngine.
struct Shelf {
    std::uint32_t size;
    std::uint32_t x = 1;
    std::uint32_t y = 1;
    std::uint32_t row = 0;

    explicit Shelf(std::uint32_t size_) : size(size_) {}

    std::optional<std::pair<std::uint32_t, std::uint32_t>> allocate(std::uint32_t w, std::uint32_t h) {
        if (x + w + 1 > size) {
            x = 1;
            y += row + 1;
            row = 0;
        }
        if (y + h + 1 > size || w + 2 > size) {
            return std::nullopt;
        }
        const std::pair<std::uint32_t, std::uint32_t> at{x, y};
        x += w + 1;
        row = row > h ? row : h;
        return at;
    }
};

std::uint64_t layout_hash(std::string_view textv, const TextStyle& st) {
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&](const void* data, std::size_t len) {
        const auto* p = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < len; ++i) {
            h = (h ^ p[i]) * 1099511628211ull;
        }
    };
    mix(textv.data(), textv.size());
    const std::uint32_t size_bits = float_bits(st.size);
    mix(&size_bits, 4);
    mix(&st.weight, sizeof(st.weight));
    mix(&st.mono, sizeof(st.mono));
    if (st.wrap) {
        const std::uint32_t wrap_bits = float_bits(*st.wrap);
        mix(&wrap_bits, 4);
    }
    mix(&st.align, sizeof(st.align));
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdull;
    h ^= h >> 33;
    return h;
}

}  // namespace

// --- TextLayout caret and hit ------------------------------------------------

std::tuple<float, float, float> TextLayout::caret(std::size_t index) const {
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        const TextLine& l = lines_[i];
        const bool last = i + 1 == lines_.size();
        if (index <= l.end || last) {
            const bool next_starts_here =
                !last && lines_[i + 1].start == index && index == l.end;
            if (next_starts_here) continue;
            float x = 0.0f;
            for (auto it = l.stops.rbegin(); it != l.stops.rend(); ++it) {
                if (it->first <= index) {
                    x = it->second;
                    break;
                }
            }
            return {x, l.top, l.height};
        }
    }
    return {0.0f, 0.0f, font_size * 1.3f};
}

std::size_t TextLayout::hit(const Vec2& point) const {
    const TextLine* line = nullptr;
    for (const TextLine& l : lines_) {
        if (point.y < l.top + l.height) {
            line = &l;
            break;
        }
    }
    if (!line && !lines_.empty()) line = &lines_.back();
    if (!line) return 0;
    std::size_t best_index = line->start;
    float best = std::numeric_limits<float>::max();
    for (const auto& [i, x] : line->stops) {
        const float d = std::abs(x - point.x);
        if (d < best) {
            best = d;
            best_index = i;
        }
    }
    return best_index;
}

// --- TextEngine --------------------------------------------------------------

struct TextEngine::Impl {
    text::Shaper shaper;

    double retention = 30.0;
    double time = 0.0;
    std::uint64_t frame = 0;
    float ppp = 1.0f;
    bool full = false;
    std::uint32_t atlas_size = ATLAS_SIZE;
    bool atlas_reset = false;
    bool grown = false;
    std::vector<AtlasUpload> uploads;

    std::unordered_map<AtlasKey, std::optional<AtlasEntry>, AtlasKeyHash> atlas;
    Shelf shelf{ATLAS_SIZE};
    Shelf sprite_shelf{SPRITE_ATLAS_SIZE};

    bool has_family(const std::string& name) const;
    std::string pick_family(const std::vector<std::string_view>& names, const char* fallback) const;

    void grow_atlas();
    std::optional<AtlasEntry> insert(
        bool color,
        std::uint32_t w,
        std::uint32_t h,
        std::vector<std::uint8_t> data,
        const Vec2& offset);

    struct Raster {
        std::vector<std::uint8_t> data;
        std::uint32_t w = 0;
        std::uint32_t h = 0;
        float left = 0.0f;
        float top = 0.0f;
        bool color = false;
    };
    std::optional<Raster> rasterize_glyph(
        const Glyph& g,
        float px,
        SubpixelBin::Bin x_bin,
        SubpixelBin::Bin y_bin);
};

bool TextEngine::Impl::has_family(const std::string& name) const {
    for (const text::MatchKey& k : shaper.db.match_keys(name, 400)) {
        if (shaper.db.face_has_family(k.id, name)) return true;
    }
    return false;
}

std::string TextEngine::Impl::pick_family(
    const std::vector<std::string_view>& names,
    const char* fallback) const {
    for (const std::string_view name : names) {
        if (has_family(std::string(name))) return std::string(name);
    }
    return fallback;
}

void TextEngine::Impl::grow_atlas() {
    grown = true;
    atlas_size *= 2;
    shelf.size = atlas_size;
    for (auto& [key, entry] : atlas) {
        if (entry && !entry->color) {
            for (float& v : entry->uv) v *= 0.5f;
        }
    }
}

std::optional<AtlasEntry> TextEngine::Impl::insert(
    bool color,
    std::uint32_t w,
    std::uint32_t h,
    std::vector<std::uint8_t> data,
    const Vec2& offset) {
    std::optional<std::pair<std::uint32_t, std::uint32_t>> place;
    if (color) {
        place = sprite_shelf.allocate(w, h);
    } else {
        place = shelf.allocate(w, h);
        if (!place && atlas_size < MAX_ATLAS_SIZE) {
            grow_atlas();
            place = shelf.allocate(w, h);
        }
    }
    const float size = static_cast<float>(color ? SPRITE_ATLAS_SIZE : atlas_size);
    if (!place) {
        full = true;
        return std::nullopt;
    }
    const auto [x, y] = *place;
    uploads.push_back(AtlasUpload{color, x, y, w, h, std::move(data)});
    AtlasEntry entry;
    entry.uv[0] = static_cast<float>(x) / size;
    entry.uv[1] = static_cast<float>(y) / size;
    entry.uv[2] = static_cast<float>(x + w) / size;
    entry.uv[3] = static_cast<float>(y + h) / size;
    entry.offset = offset;
    entry.size = vec2(static_cast<float>(w), static_cast<float>(h));
    entry.color = color;
    return entry;
}

std::optional<TextEngine::Impl::Raster> TextEngine::Impl::rasterize_glyph(
    const Glyph& g,
    float px,
    SubpixelBin::Bin x_bin,
    SubpixelBin::Bin y_bin) {
    text::Face* face = shaper.db.face(g.face);
    if (!face || !face->ft) return std::nullopt;
    FT_Face ft = face->ft;
    // Size in 26.6 points at 72 dpi gives the size in pixels.
    const FT_F26Dot6 size266 = static_cast<FT_F26Dot6>(std::lround(px * 64.0f));
    if (FT_Set_Char_Size(ft, size266, size266, 72, 72) != 0) return std::nullopt;
    const FT_Int32 load_flags = FT_LOAD_DEFAULT | FT_LOAD_COLOR;
    if (FT_Load_Glyph(ft, g.glyph, load_flags) != 0) return std::nullopt;
    // Subpixel placement: translate the outline by the bin fractions.
    if (ft->glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
        const FT_Pos dx = static_cast<FT_Pos>(std::lround(SubpixelBin::as_float(x_bin) * 64.0f));
        const FT_Pos dy = static_cast<FT_Pos>(std::lround(SubpixelBin::as_float(y_bin) * 64.0f));
        FT_Outline_Translate(&ft->glyph->outline, dx, dy);
    }
    if (FT_Render_Glyph(ft->glyph, FT_RENDER_MODE_NORMAL) != 0) return std::nullopt;
    const FT_Bitmap& bitmap = ft->glyph->bitmap;
    if (bitmap.width == 0 || bitmap.rows == 0) return std::nullopt;

    Raster out;
    out.w = bitmap.width;
    out.h = bitmap.rows;
    out.left = static_cast<float>(ft->glyph->bitmap_left);
    out.top = static_cast<float>(ft->glyph->bitmap_top);
    out.color = bitmap.pixel_mode == FT_PIXEL_MODE_BGRA;
    if (bitmap.pixel_mode == FT_PIXEL_MODE_GRAY) {
        out.data.assign(bitmap.buffer, bitmap.buffer + bitmap.width * bitmap.rows);
    } else if (bitmap.pixel_mode == FT_PIXEL_MODE_BGRA) {
        out.data.assign(bitmap.buffer, bitmap.buffer + bitmap.width * bitmap.rows * 4);
    } else if (bitmap.pixel_mode == FT_PIXEL_MODE_MONO) {
        out.data.assign(static_cast<std::size_t>(bitmap.width) * bitmap.rows, 0);
        for (unsigned y = 0; y < bitmap.rows; ++y) {
            for (unsigned x = 0; x < bitmap.width; ++x) {
                const unsigned char byte = bitmap.buffer[y * bitmap.pitch + (x >> 3)];
                if (byte & (0x80 >> (x & 7))) {
                    out.data[static_cast<std::size_t>(y) * bitmap.width + x] = 255;
                }
            }
        }
    } else {
        return std::nullopt;
    }
    return out;
}

TextEngine::TextEngine() : impl_(new Impl) {
    impl_->shaper.db.load_system_fonts();
    // The platform's own interface font, so text matches other native apps.
    sans = impl_->pick_family(
        {"SF Pro Text", ".SF NS", "Inter", "Segoe UI Variable", "Segoe UI", "Cantarell",
         "Noto Sans", "DejaVu Sans", "Arial"},
        "sans-serif");
    mono = impl_->pick_family(
        {"SF Mono", "Cascadia Mono", "Consolas", "JetBrains Mono", "Menlo",
         "DejaVu Sans Mono"},
        "monospace");
}

TextEngine::~TextEngine() { delete impl_; }

TextEngine::TextEngine(TextEngine&& other) noexcept
    : impl_(other.impl_), layouts_(std::move(other.layouts_)) {
    other.impl_ = nullptr;
    sans = std::move(other.sans);
    mono = std::move(other.mono);
}

TextEngine& TextEngine::operator=(TextEngine&& other) noexcept {
    if (this != &other) {
        delete impl_;
        impl_ = other.impl_;
        other.impl_ = nullptr;
        layouts_ = std::move(other.layouts_);
        sans = std::move(other.sans);
        mono = std::move(other.mono);
    }
    return *this;
}

void TextEngine::add_font(std::vector<std::uint8_t> bytes) {
    impl_->shaper.db.load_font_data(std::move(bytes));
    layouts_.clear();
}

void TextEngine::set_retention(double keep) {
    impl_->retention = keep;
}

std::size_t TextEngine::cached_layouts() const {
    return layouts_.size();
}

void TextEngine::begin_frame(float pixels_per_point, double time) {
    Impl& impl = *impl_;
    ++impl.frame;
    impl.time = time;
    if (pixels_per_point != impl.ppp) {
        impl.ppp = pixels_per_point;
        layouts_.clear();
        impl.full = true;
    }
    if (impl.full) {
        // Start over with an empty atlas; visible glyphs are rasterized
        // again during this frame.
        impl.full = false;
        impl.atlas.clear();
        impl.shelf = Shelf(impl.atlas_size);
        impl.sprite_shelf = Shelf(SPRITE_ATLAS_SIZE);
        impl.uploads.clear();
        impl.atlas_reset = true;
    }
    if (impl.frame % 240 == 0) {
        // A budget keeps text that changes all the time, such as a clock,
        // from filling memory while the time limit has not passed.
        const double keep = layouts_.size() > 20000 ? 0.0 : impl.retention;
        const std::uint64_t f = impl.frame;
        const double now = impl.time;
        for (auto it = layouts_.begin(); it != layouts_.end();) {
            const CachedLayout& c = it->second;
            if (f - c.used_frame < 240 || now - c.used_time < keep) {
                ++it;
            } else {
                it = layouts_.erase(it);
            }
        }
    }
}

std::shared_ptr<const TextLayout> TextEngine::layout(
    std::string_view text,
    const TextStyle& style) {
    const std::uint64_t key = layout_hash(text, style);
    if (auto it = layouts_.find(key); it != layouts_.end()) {
        it->second.used_frame = impl_->frame;
        it->second.used_time = impl_->time;
        return it->second.layout;
    }
    auto out = std::make_shared<TextLayout>();
    shape_text(*out, text, style);
    layouts_.emplace(key, CachedLayout{out, impl_->frame, impl_->time});
    return out;
}

void TextEngine::shape_text(TextLayout& out, std::string_view text, const TextStyle& st) {
    const Impl& impl = *impl_;
    const float ppp = impl.ppp;
    const float px = st.size * ppp;
    const float line_h = std::nearbyint(px * 1.28f);
    const std::string family = st.mono ? mono : sans;
    const std::optional<text::LayoutAlign> align =
        st.align == TextAlign::Left
        ? std::optional<text::LayoutAlign>{}
        : std::optional<text::LayoutAlign>(
              st.align == TextAlign::Center ? text::LayoutAlign::Center
                                            : text::LayoutAlign::Right);

    // Paragraphs, as cosmic-text's LineIter splits them: text between line
    // endings, plus a final empty paragraph when the text ends with one.
    std::vector<std::pair<std::size_t, std::size_t>> paragraphs;
    std::size_t at = 0;
    bool ended_with_newline = !text.empty() && text.back() == '\n';
    while (true) {
        const std::size_t nl = text.find('\n', at);
        if (nl == std::string_view::npos) {
            if (at < text.size() || paragraphs.empty()) {
                paragraphs.emplace_back(at, text.size());
            }
            break;
        }
        paragraphs.emplace_back(at, nl);
        at = nl + 1;
    }
    if (ended_with_newline) {
        paragraphs.emplace_back(text.size(), text.size());
    }

    std::vector<Glyph>& glyphs = TextLayout::Access::glyphs(out);
    std::vector<TextLine>& lines = TextLayout::Access::lines(out);
    float width = 0.0f;
    float line_top = 0.0f;

    for (const auto& [p_start, p_end] : paragraphs) {
        text::ShapeRequest request;
        request.text = text.substr(p_start, p_end - p_start);
        request.family = family;
        request.weight = static_cast<std::uint16_t>(st.weight);
        request.font_size = px;
        request.wrap = st.wrap ? text::Wrap::WordOrGlyph : text::Wrap::None;
        request.width = st.wrap ? std::optional<float>(*st.wrap * ppp) : std::optional<float>{};
        request.align = align;
        const std::vector<LayoutLine> layout = impl_->shaper.layout_paragraph(request);

        const std::size_t base = p_start;
        for (const LayoutLine& l : layout) {
            const float glyph_height = l.max_ascent + l.max_descent;
            const float centering = (line_h - glyph_height) * 0.5f;
            const float line_y = line_top + centering + l.max_ascent;
            std::size_t start = static_cast<std::size_t>(-1);
            std::size_t end = 0;
            std::vector<std::pair<std::size_t, float>> stops;
            stops.reserve(l.glyphs.size() + 1);
            float last_x = 0.0f;
            for (const LayoutGlyph& g : l.glyphs) {
                glyphs.push_back(Glyph{
                    vec2(
                        (g.x + g.font_size * g.x_offset) / ppp,
                        (line_y + g.y - g.font_size * g.y_offset) / ppp),
                    g.face,
                    g.glyph,
                    g.weight,
                    0,
                });
                stops.emplace_back(base + g.start, g.x / ppp);
                start = std::min(start, base + g.start);
                end = std::max(end, base + g.end);
                last_x = (g.x + g.w) / ppp;
            }
            if (start == static_cast<std::size_t>(-1)) {
                start = base;
                end = base;
            }
            stops.emplace_back(end, last_x);
            const float first = l.glyphs.empty() ? 0.0f : l.glyphs.front().x / ppp;
            width = std::max(width, last_x - std::min(first, 0.0f));
            lines.push_back(TextLine{
                line_top / ppp,
                line_h / ppp,
                start,
                end,
                std::move(stops),
            });
            line_top += line_h;
        }
    }

    if (lines.empty()) {
        lines.push_back(TextLine{0.0f, line_h / ppp, 0, 0, {{0, 0.0f}}});
    }
    if (st.wrap && st.align != TextAlign::Left) {
        width = *st.wrap;
    }
    out.font_size = st.size;
    out.size =
        vec2(width, lines.empty() ? line_h / ppp : lines.back().top + lines.back().height);
}

std::optional<std::pair<AtlasEntry, Vec2>> TextEngine::glyph(
    const Glyph& g,
    float px,
    const Vec2& pos) {
    const auto [xi, x_bin] = SubpixelBin::make(pos.x);
    const auto [yi, y_bin] = SubpixelBin::make(pos.y);
    AtlasKey key;
    key.icon = false;
    key.face = g.face;
    key.glyph = g.glyph;
    key.font_size_bits = float_bits(px);
    key.x_bin = x_bin;
    key.y_bin = y_bin;
    key.weight = g.weight;
    key.flags = g.flags;
    const Vec2 origin = vec2(static_cast<float>(xi), static_cast<float>(yi));
    if (auto it = impl_->atlas.find(key); it != impl_->atlas.end()) {
        if (it->second) {
            return std::make_pair(*it->second, origin);
        }
        return std::nullopt;
    }
    std::optional<AtlasEntry> entry;
    if (auto raster = impl_->rasterize_glyph(g, px, x_bin, y_bin)) {
        const bool color = raster->color;
        std::vector<std::uint8_t> data = std::move(raster->data);
        if (!color && raster->w * 4 == data.size()) {
            // Grayscale delivered as BGRA by a color face: take one channel.
            std::vector<std::uint8_t> gray(data.size() / 4);
            for (std::size_t i = 0; i < gray.size(); ++i) {
                gray[i] = data[i * 4 + 1];
            }
            data = std::move(gray);
        }
        entry = impl_->insert(
            color, raster->w, raster->h, std::move(data), vec2(raster->left, -raster->top));
    }
    impl_->atlas.emplace(key, entry);
    if (entry) {
        return std::make_pair(*entry, origin);
    }
    return std::nullopt;
}

std::optional<AtlasEntry> TextEngine::icon(Icon icon, std::uint32_t px) {
    AtlasKey key;
    key.icon = true;
    key.icon_kind = icon;
    key.icon_px = px;
    if (auto it = impl_->atlas.find(key); it != impl_->atlas.end()) {
        return it->second;
    }
    IconRaster raster = rasterize_icon(icon, px);
    std::optional<AtlasEntry> entry =
        impl_->insert(false, raster.w, raster.h, std::move(raster.data), Vec2());
    impl_->atlas.emplace(key, entry);
    return entry;
}

std::vector<AtlasUpload>& TextEngine::uploads() {
    return impl_->uploads;
}

std::uint32_t TextEngine::atlas_size() const {
    return impl_->atlas_size;
}

bool TextEngine::take_atlas_reset() {
    const bool r = impl_->atlas_reset;
    impl_->atlas_reset = false;
    return r;
}

bool TextEngine::take_grown() {
    const bool g = impl_->grown;
    impl_->grown = false;
    return g;
}

bool TextEngine::needs_rebuild() const {
    return impl_->full;
}

}  // namespace fluido
