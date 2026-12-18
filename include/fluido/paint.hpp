// Painting: shapes, text, images, masks and glass. Widgets paint in points.
// The draw list stores pixels, ready for the GPU.

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include <fluido/color.hpp>
#include <fluido/geometry.hpp>
#include <fluido/icon.hpp>
#include <fluido/material.hpp>
#include <fluido/text.hpp>

namespace fluido {

struct Paint;

/// Handle to an uploaded image. Index 0 is a white pixel.
struct ImageId {
    std::uint32_t value = 0;

    ImageId() = default;
    constexpr explicit ImageId(std::uint32_t v) : value(v) {}

    friend constexpr bool operator==(const ImageId& a, const ImageId& b) {
        return a.value == b.value;
    }
    friend constexpr bool operator!=(const ImageId& a, const ImageId& b) {
        return a.value != b.value;
    }
};

/// How far the edges of a mask fade out, in points. 0 is a hard edge.
struct Feather {
    /// Fade at the left edge.
    float left = 0.0f;
    /// Fade at the top edge.
    float top = 0.0f;
    /// Fade at the right edge.
    float right = 0.0f;
    /// Fade at the bottom edge.
    float bottom = 0.0f;
};

/// Draws shapes, text, images and glass into one layer. Get one from
/// `Ui::painter` or `Context::painter`. All positions are in points.
class Painter {
  public:
    /// (Internal) the layer painted into.
    std::size_t layer = 0;
    /// Nothing is painted outside this rectangle.
    Rect clip;
    /// Mask applied to everything painted. 0 is none.
    std::uint32_t mask = 0;
    /// Opacity of everything painted, from 0 to 1.
    float opacity = 1.0f;

    Painter(Paint& paint, TextEngine& text, std::size_t layer, const Rect& clip, bool hidden);

    /// Adds a mask and returns its number, for `with_mask`. Paint shows
    /// inside `rect`, or outside with `invert`. `feather` fades the edges of
    /// the rectangle.
    ///
    /// The new mask is combined with the painter's current mask, so content
    /// a widget masks for itself still fades at the edge of a scroll area.
    std::uint32_t add_mask(
        const Rect& rect,
        const Corner& corner,
        bool invert,
        const Feather& feather);

    /// Runs `f` with `mask` applied to everything it paints.
    template <typename F>
    void with_mask(std::uint32_t new_mask, F&& f) {
        const std::uint32_t old = this->mask;
        this->mask = new_mask;
        f(*this);
        this->mask = old;
    }

    /// Fills a rectangle.
    void fill(const Rect& rect, const Corner& corner, Color color);
    /// Fills a rectangle with a linear gradient from `start` to `end`.
    /// `direction` is in coordinates where the rectangle runs from 0 to 1,
    /// so `vec2(0.0f, 1.0f)` goes from top to bottom.
    void gradient(
        const Rect& rect,
        const Corner& corner,
        Color start,
        Color end,
        const Vec2& direction);
    /// Draws the outline of a rectangle, centered on its edge.
    void stroke(const Rect& rect, const Corner& corner, float width, Color color);
    /// Draws a soft shadow of a rectangle, blurred by `softness` points.
    void shadow(const Rect& rect, const Corner& corner, float softness, Color color);
    /// Draws a line from `from` to `to` with round ends.
    void line(const Vec2& from, const Vec2& to, float width, Color color);
    /// Draws an arc with round ends around `center`. Angles are in radians,
    /// clockwise from the right. The color runs from `start_color` to
    /// `end_color` along the arc.
    void arc(
        const Vec2& center,
        float radius,
        float width,
        float start,
        float sweep,
        Color start_color,
        Color end_color);
    /// Draws the part `uv` (0 to 1 on both axes) of an image into `rect`,
    /// multiplied by `tint`.
    void image(const Rect& rect, const Corner& corner, ImageId image, const Rect& uv, Color tint);
    /// Draws laid out text with its top left corner at `position`.
    void text(const Vec2& position, const std::shared_ptr<const TextLayout>& layout, Color color);
    /// Draws text scaled around `origin`. It is rasterized close to its
    /// final size, so it stays sharp while a control grows or shrinks.
    void text_scaled(
        const Vec2& position,
        const std::shared_ptr<const TextLayout>& layout,
        Color color,
        float scale,
        const Vec2& origin);
    /// Draws text centered in `rect`, scaled around the center.
    void text_centered(
        const Rect& rect,
        const std::shared_ptr<const TextLayout>& layout,
        Color color,
        float scale);
    /// Draws an icon `size` points wide, centered on `center`.
    void icon(const Vec2& center, float size, Icon icon, Color color);
    /// Blurs what is already painted under `rect` by `radius` points, on
    /// this layer and below. Use it to soften content while it appears or
    /// disappears. A radius below half a point does nothing.
    void blur(const Rect& rect, const Corner& corner, float radius);
    /// Paints a glass element. It bends and blurs everything painted before
    /// it, on this layer and below.
    void glass(const Glass& g);

    Paint& paint() { return *paint_; }
    TextEngine& text_engine() { return *text_; }

  private:
    friend struct PaintAccess;

    void push_shape(struct ShapeInst s, ImageId image);
    struct ShapeInst base_shape(const Rect& r, Color color);
    void round_shape(struct ShapeInst& s, const Rect& r, const Corner& corner);
    std::array<float, 4> to_px(const Rect& r) const;

    Paint* paint_;
    TextEngine* text_;
    /// Inside `Context::hidden`: nothing is painted.
    bool hidden_ = false;
};

}  // namespace fluido

/// ImageId is used as a map key.
template <>
struct std::hash<fluido::ImageId> {
    std::size_t operator()(const fluido::ImageId& id) const noexcept {
        return std::hash<std::uint32_t>{}(id.value);
    }
};
