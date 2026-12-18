// Text layout. Text uses the interface font of the platform, shaped by
// HarfBuzz over FreeType-loaded faces with ICU segmentation and bidi, laid
// out with the cosmic-text algorithm of the upstream reference. Layouts are
// cached, so laying out the same text every frame is cheap.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fluido/geometry.hpp>
#include <fluido/icon.hpp>

namespace fluido {

/// (Internal) Width and height of the monochrome glyph atlas.
inline constexpr std::uint32_t ATLAS_SIZE = 2048;
/// (Internal) The glyph atlas grows to this size before it is ever cleared.
inline constexpr std::uint32_t MAX_ATLAS_SIZE = 4096;
/// (Internal) Width and height of the color glyph/sprite atlas.
inline constexpr std::uint32_t SPRITE_ATLAS_SIZE = 1024;

/// Font weight.
enum class Weight {
    /// 400.
    Regular = 400,
    /// 500.
    Medium = 500,
    /// 600.
    Semibold = 600,
    /// 700.
    Bold = 700,
};

/// Horizontal alignment of wrapped lines.
enum class TextAlign {
    /// Lines start at the left edge.
    Left,
    /// Lines are centered.
    Center,
    /// Lines end at the right edge.
    Right,
};

/// How text is set: size, weight, font and wrapping.
struct TextStyle {
    /// Font size in points.
    float size = 14.0f;
    /// Font weight.
    Weight weight = Weight::Regular;
    /// Use the monospace font.
    bool mono = false;
    /// Wrap lines at this width in points. `std::nullopt` keeps one line.
    std::optional<float> wrap;
    /// Alignment of wrapped lines.
    TextAlign align = TextAlign::Left;

    /// Creates a regular, unwrapped style of `size` points.
    static TextStyle make(float size) { return TextStyle{size, Weight::Regular, false, {}, TextAlign::Left}; }

    /// Sets the weight.
    TextStyle with_weight(Weight w) const {
        TextStyle s = *this;
        s.weight = w;
        return s;
    }
    /// Uses the monospace font.
    TextStyle mono_() const {
        TextStyle s = *this;
        s.mono = true;
        return s;
    }
    /// Wraps lines at `width` points.
    TextStyle with_wrap(float width) const {
        TextStyle s = *this;
        s.wrap = width;
        return s;
    }
    /// Sets the alignment of wrapped lines.
    TextStyle with_align(TextAlign a) const {
        TextStyle s = *this;
        s.align = a;
        return s;
    }
};

/// (Internal) One positioned glyph of a layout, in points, before
/// rasterization.
struct Glyph {
    /// Pen position in points, relative to the layout origin. `y` is the
    /// baseline.
    Vec2 pos;
    /// (Internal) face used to draw the glyph.
    std::uint32_t face;
    /// (Internal) glyph index in that face.
    std::uint16_t glyph;
    /// (Internal) font weight of the run.
    std::uint16_t weight;
    /// (Internal) rasterization flags.
    std::uint32_t flags;
};

/// (Internal) One laid out line, in points.
struct TextLine {
    float top = 0.0f;
    float height = 0.0f;
    /// Byte range in the source text.
    std::size_t start = 0;
    std::size_t end = 0;
    /// (byte offset, x) for every cursor stop on the line, in order.
    std::vector<std::pair<std::size_t, float>> stops;
};

/// Text that has been shaped and laid out. Paint it with `Painter::text`.
class TextLayout {
  public:
    /// Size of the laid out text in points.
    Vec2 size;
    /// Font size it was laid out at.
    float font_size = 0.0f;

    TextLayout() = default;

    /// Returns the caret before byte `index` as `(x, top, height)`.
    std::tuple<float, float, float> caret(std::size_t index) const;

    /// Returns the byte index closest to `point`.
    std::size_t hit(const Vec2& point) const;

    /// (Internal) the positioned glyphs and lines.
    const std::vector<Glyph>& glyphs() const { return glyphs_; }
    const std::vector<TextLine>& lines() const { return lines_; }

    struct Access {
        friend class TextEngine;
      private:
        static std::vector<Glyph>& glyphs(TextLayout& l) { return l.glyphs_; }
        static std::vector<TextLine>& lines(TextLayout& l) { return l.lines_; }
    };

  private:
    std::vector<Glyph> glyphs_;
    std::vector<TextLine> lines_;
};

/// (Internal) where a rasterized glyph lives in its atlas.
struct AtlasEntry {
    float uv[4];
    Vec2 offset;
    Vec2 size;
    bool color;
};

/// (Internal) a pending atlas upload.
struct AtlasUpload {
    bool color;
    std::uint32_t x, y, w, h;
    std::vector<std::uint8_t> data;
};

/// Lays out text and keeps the fonts. Reach it through `Context::text`.
class TextEngine {
  public:
    TextEngine();
    ~TextEngine();
    TextEngine(TextEngine&&) noexcept;
    TextEngine& operator=(TextEngine&&) noexcept;
    TextEngine(const TextEngine&) = delete;
    TextEngine& operator=(const TextEngine&) = delete;

    /// Adds a font file. Its family becomes available by name.
    void add_font(std::vector<std::uint8_t> bytes);

    /// Keeps layouts that are not drawn for at least `keep` seconds. A layout
    /// is dropped only when both this time and 240 frames have passed since
    /// it was last used. The default is 30 seconds.
    void set_retention(double keep) { retention_ = keep; }

    /// Number of laid out texts in the cache.
    std::size_t cached_layouts() const { return layouts_.size(); }

    /// Family name of the interface font. Change it after `add_font` to use
    /// your own font.
    std::string sans;
    /// Family name of the monospace font.
    std::string mono;

    /// Lays out `text` in `style`. Results are cached.
    std::shared_ptr<const TextLayout> layout(std::string_view text, const TextStyle& style);

    /// Rasterize (or fetch) a glyph drawn at pixel position `pos`. Returns
    /// the entry plus the integer pixel origin.
    std::optional<std::pair<AtlasEntry, Vec2>> glyph(const Glyph& g, float px, const Vec2& pos);

    /// Icon rasterized at `px` by `px` pixels.
    std::optional<AtlasEntry> icon(Icon icon, std::uint32_t px);

    /// (Internal) starts a frame at the given scale and time.
    void begin_frame(float pixels_per_point, double time);

    /// (Internal) drains the pending atlas uploads.
    std::vector<AtlasUpload>& uploads() { return uploads_; }

    /// (Internal) width of the monochrome atlas in pixels.
    std::uint32_t atlas_size() const { return atlas_size_; }

    /// (Internal) the atlas was emptied since the renderer last uploaded.
    bool take_atlas_reset() {
        const bool r = atlas_reset_;
        atlas_reset_ = false;
        return r;
    }

    /// (Internal) the atlas grew during this frame; the renderer copies the
    /// old pixels over.
    bool take_grown() {
        const bool g = grown_;
        grown_ = false;
        return g;
    }

    /// (Internal) the atlas overflowed during this frame; it is rebuilt on
    /// the next one.
    bool needs_rebuild() const { return full_; }

    struct Impl;

  private:
    Impl* impl_ = nullptr;

    // Mirror of the upstream fields kept outside Impl for cheap access.
    struct CachedLayout {
        std::shared_ptr<TextLayout> layout;
        std::uint64_t used_frame;
        double used_time;
    };
    std::unordered_map<std::uint64_t, CachedLayout> layouts_;
    double retention_ = 30.0;
    double time_ = 0.0;
    std::uint64_t frame_ = 0;
    float ppp_ = 1.0f;
    bool full_ = false;
    std::uint32_t atlas_size_ = ATLAS_SIZE;
    bool atlas_reset_ = false;
    bool grown_ = false;
    std::vector<AtlasUpload> uploads_;
};

}  // namespace fluido
