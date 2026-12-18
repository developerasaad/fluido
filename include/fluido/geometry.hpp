// Points, sizes and rectangles.
//
// All UI code works in logical points. The painter converts to physical
// pixels with `Context::pixels_per_point`.

#pragma once

#include <cmath>
#include <cstdint>

namespace fluido {

/// A point or a size in points.
struct Vec2 {
    /// Horizontal component, growing to the right.
    float x = 0.0f;
    /// Vertical component, growing downwards.
    float y = 0.0f;

    /// `(0, 0)`.
    static constexpr Vec2 ZERO() { return Vec2{}; }

    /// Creates a vector with both components set to `value`.
    static constexpr Vec2 splat(float value) { return Vec2{value, value}; }

    /// Returns the length.
    float length() const { return std::hypot(x, y); }

    /// Returns a vector of length 1 in the same direction, or zero for a
    /// zero vector.
    Vec2 normalized() const {
        const float l = length();
        return l > 1e-6f ? *this / l : ZERO();
    }

    /// Returns the dot product.
    float dot(const Vec2& other) const { return x * other.x + y * other.y; }

    /// Returns the smaller of each component.
    constexpr Vec2 min(const Vec2& other) const {
        return Vec2{x < other.x ? x : other.x, y < other.y ? y : other.y};
    }

    /// Returns the larger of each component.
    constexpr Vec2 max(const Vec2& other) const {
        return Vec2{x > other.x ? x : other.x, y > other.y ? y : other.y};
    }

    /// Returns the absolute value of each component.
    constexpr Vec2 abs() const { return Vec2{x < 0 ? -x : x, y < 0 ? -y : y}; }

    /// Mixes towards `other`: `t` = 0 gives `*this`, 1 gives `other`.
    constexpr Vec2 lerp(const Vec2& other, float t) const {
        return *this + (other - *this) * t;
    }

    friend constexpr Vec2 operator+(const Vec2& a, const Vec2& b) { return Vec2{a.x + b.x, a.y + b.y}; }
    friend constexpr Vec2 operator-(const Vec2& a, const Vec2& b) { return Vec2{a.x - b.x, a.y - b.y}; }
    friend constexpr Vec2 operator*(const Vec2& a, float f) { return Vec2{a.x * f, a.y * f}; }
    friend constexpr Vec2 operator*(float f, const Vec2& a) { return a * f; }
    friend constexpr Vec2 operator/(const Vec2& a, float d) { return Vec2{a.x / d, a.y / d}; }
    friend constexpr Vec2 operator-(const Vec2& a) { return Vec2{-a.x, -a.y}; }
    Vec2& operator+=(const Vec2& other) { *this = *this + other; return *this; }
    Vec2& operator-=(const Vec2& other) { *this = *this - other; return *this; }
    friend constexpr bool operator==(const Vec2& a, const Vec2& b) {
        return a.x == b.x && a.y == b.y;
    }
    friend constexpr bool operator!=(const Vec2& a, const Vec2& b) { return !(a == b); }
};

/// Creates a `Vec2`.
constexpr Vec2 vec2(float x, float y) { return Vec2{x, y}; }

/// Mixes two numbers: `t` = 0 gives `a`, 1 gives `b`.
constexpr float lerp(float a, float b, float t) { return a + (b - a) * t; }

/// Returns 0 below `edge0`, 1 above `edge1`, and a smooth S curve between.
inline float smoothstep(float edge0, float edge1, float x) {
    const float t = (x - edge0) / (edge1 - edge0);
    const float c = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return c * c * (3.0f - 2.0f * c);
}

/// An axis aligned rectangle in points, from its top left corner `min` to
/// its bottom right corner `max`.
struct Rect {
    /// Top left corner.
    Vec2 min;
    /// Bottom right corner.
    Vec2 max;

    /// A rectangle larger than any window. Use it as a clip that clips
    /// nothing.
    static constexpr Rect EVERYTHING() {
        return Rect{vec2(-1e6f, -1e6f), vec2(1e6f, 1e6f)};
    }
    /// An inverted rectangle, the starting point for `Rect::union`.
    static constexpr Rect NOTHING() { return Rect{vec2(1e6f, 1e6f), vec2(-1e6f, -1e6f)}; }

    /// Creates a rectangle from its top left corner and its size.
    static constexpr Rect from_min_size(const Vec2& min, const Vec2& size) {
        return Rect{min, min + size};
    }
    /// Creates a rectangle from its center and its size.
    static constexpr Rect from_center_size(const Vec2& center, const Vec2& size) {
        return Rect{center - size * 0.5f, center + size * 0.5f};
    }

    /// Returns the width.
    constexpr float width() const { return max.x - min.x; }
    /// Returns the height.
    constexpr float height() const { return max.y - min.y; }
    /// Returns the width and height.
    constexpr Vec2 size() const { return max - min; }
    /// Returns the center point.
    constexpr Vec2 center() const { return (min + max) * 0.5f; }
    /// Returns the x of the left edge.
    constexpr float left() const { return min.x; }
    /// Returns the x of the right edge.
    constexpr float right() const { return max.x; }
    /// Returns the y of the top edge.
    constexpr float top() const { return min.y; }
    /// Returns the y of the bottom edge.
    constexpr float bottom() const { return max.y; }

    /// Returns `true` if `point` is inside. The right and bottom edges are
    /// outside.
    constexpr bool contains(const Vec2& point) const {
        return point.x >= min.x && point.x < max.x && point.y >= min.y && point.y < max.y;
    }

    /// Returns `true` if the two rectangles overlap.
    constexpr bool intersects(const Rect& other) const {
        return min.x < other.max.x && other.min.x < max.x && min.y < other.max.y && other.min.y < max.y;
    }

    /// Returns the overlap of the two rectangles. It is empty, see
    /// `Rect::is_positive`, when they do not overlap.
    constexpr Rect intersect(const Rect& other) const {
        return Rect{min.max(other.min), max.min(other.max)};
    }

    /// Returns the smallest rectangle that contains both.
    constexpr Rect union_with(const Rect& other) const {
        return Rect{min.min(other.min), max.max(other.max)};
    }

    /// Returns `true` if the width and height are larger than zero.
    constexpr bool is_positive() const { return max.x > min.x && max.y > min.y; }

    /// Grows every side by `amount`.
    constexpr Rect expand(float amount) const { return expand2(Vec2::splat(amount)); }

    /// Grows the left and right sides by `amount.x`, the top and bottom by
    /// `amount.y`.
    constexpr Rect expand2(const Vec2& amount) const {
        return Rect{min - amount, max + amount};
    }

    /// Shrinks every side by `amount`.
    constexpr Rect shrink(float amount) const { return expand(-amount); }

    /// Shrinks the left and right sides by `amount.x`, the top and bottom by
    /// `amount.y`.
    constexpr Rect shrink2(const Vec2& amount) const { return expand2(-amount); }

    /// Moves the rectangle by `offset`.
    constexpr Rect translate(const Vec2& offset) const {
        return Rect{min + offset, max + offset};
    }

    /// Scales width and height around the center.
    constexpr Rect scale_from_center(float scale_x, float scale_y) const {
        return from_center_size(
            center(), vec2(width() * scale_x, height() * scale_y));
    }

    /// Mixes towards `other`: `t` = 0 gives `*this`, 1 gives `other`.
    constexpr Rect lerp(const Rect& other, float t) const {
        return Rect{min.lerp(other.min, t), max.lerp(other.max, t)};
    }

    /// Rounds the edges to whole physical pixels.
    Rect snap(float pixels_per_point) const;

    /// Moves the rectangle, without resizing it, so it lies inside `outer`.
    /// When it is larger than `outer`, its top left corner stays inside.
    constexpr Rect clamp_inside(const Rect& outer) const {
        Vec2 d = Vec2::ZERO();
        if (max.x > outer.max.x) d.x = outer.max.x - max.x;
        if (min.x + d.x < outer.min.x) d.x = outer.min.x - min.x;
        if (max.y > outer.max.y) d.y = outer.max.y - max.y;
        if (min.y + d.y < outer.min.y) d.y = outer.min.y - min.y;
        return translate(d);
    }

    friend constexpr bool operator==(const Rect& a, const Rect& b) {
        return a.min == b.min && a.max == b.max;
    }
    friend constexpr bool operator!=(const Rect& a, const Rect& b) { return !(a == b); }
};

/// Creates a `Rect` from its top left corner and its size.
constexpr Rect rect(float x, float y, float width, float height) {
    return Rect{vec2(x, y), vec2(x + width, y + height)};
}

}  // namespace fluido
