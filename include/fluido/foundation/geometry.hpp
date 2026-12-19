// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <cmath>

#include <fluido/foundation/error.hpp>

// Export control for libfluido: the library build defines FLUIDO_API so the
// out-of-line function symbols receive default visibility; for consumers the
// macro expands to nothing and these lines are plain declarations.
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Point in logical units. Logical space is top-left origin, x right, y down.
struct Point {
    float x = 0.0F;
    float y = 0.0F;

    constexpr bool is_finite() const noexcept {
        return std::isfinite(x) && std::isfinite(y);
    }

    friend constexpr Point operator+(const Point& a, const Point& b) noexcept {
        return Point{a.x + b.x, a.y + b.y};
    }
    friend constexpr Point operator-(const Point& a, const Point& b) noexcept {
        return Point{a.x - b.x, a.y - b.y};
    }
    friend constexpr Point operator-(const Point& a) noexcept {
        return Point{-a.x, -a.y};
    }
    friend constexpr bool operator==(const Point& a, const Point& b) noexcept {
        return a.x == b.x && a.y == b.y;
    }
    friend constexpr bool operator!=(const Point& a, const Point& b) noexcept {
        return !(a == b);
    }
};

// Extent in logical units. A size is valid when both components are finite
// and nonnegative; a valid size with a zero component is empty. Negative or
// non-finite components make the size invalid, not empty: arithmetic may
// produce such intermediate values, and external boundaries must validate
// them before use.
struct Size {
    float width = 0.0F;
    float height = 0.0F;

    constexpr bool is_valid() const noexcept {
        return width >= 0.0F && height >= 0.0F && is_finite();
    }
    constexpr bool is_empty() const noexcept {
        return is_valid() && (width == 0.0F || height == 0.0F);
    }
    constexpr bool is_finite() const noexcept {
        return std::isfinite(width) && std::isfinite(height);
    }

    friend constexpr bool operator==(const Size& a, const Size& b) noexcept {
        return a.width == b.width && a.height == b.height;
    }
    friend constexpr bool operator!=(const Size& a, const Size& b) noexcept {
        return !(a == b);
    }
};

struct Insets;

// Edges of a rectangle in logical units. An empty rect (or one whose extent
// is negative or non-finite) covers no area and contains nothing; these are
// the explicit clip rules for painting and hit testing.
struct Rect {
    Point origin{};
    Size size{};

    // Covers no area: any non-positive or invalid extent.
    constexpr bool is_empty() const noexcept {
        return !(size.width > 0.0F && size.height > 0.0F);
    }
    // Finite origin and a valid extent.
    constexpr bool is_valid() const noexcept {
        return origin.is_finite() && size.is_valid();
    }

    constexpr float left() const noexcept { return origin.x; }
    constexpr float top() const noexcept { return origin.y; }
    constexpr float right() const noexcept { return origin.x + size.width; }
    constexpr float bottom() const noexcept { return origin.y + size.height; }

    // Edges are inclusive. An empty rect contains nothing.
    constexpr bool contains(const Point& point) const noexcept {
        return size.width > 0.0F && size.height > 0.0F &&
               point.x >= origin.x && point.x <= right() &&
               point.y >= origin.y && point.y <= bottom();
    }
    // Fully covers a nonempty inner rect.
    constexpr bool contains(const Rect& inner) const noexcept {
        return !inner.is_empty() && inner.origin.x >= origin.x &&
               inner.right() <= right() && inner.origin.y >= origin.y &&
               inner.bottom() <= bottom();
    }
    // Strictly positive overlap; touching edges do not intersect.
    constexpr bool intersects(const Rect& other) const noexcept {
        return !intersection(other).is_empty();
    }

    // Overlap of two rects, clamped to the shared area. Disjoint or
    // edge-touching rects produce an empty rect carrying the componentwise
    // maximum of the input origins.
    constexpr Rect intersection(const Rect& other) const noexcept {
        const float x0 = origin.x > other.origin.x ? origin.x : other.origin.x;
        const float y0 = origin.y > other.origin.y ? origin.y : other.origin.y;
        const float x1 = right() < other.right() ? right() : other.right();
        const float y1 = bottom() < other.bottom() ? bottom() : other.bottom();
        const float w = x1 - x0;
        const float h = y1 - y0;
        if (w <= 0.0F || h <= 0.0F) {
            return Rect{Point{x0, y0}, Size{}};
        }
        return Rect{Point{x0, y0}, Size{w, h}};
    }

    // Bounding box of two rects. An empty rect contributes nothing; two
    // empty rects yield the empty rect.
    constexpr Rect unite(const Rect& other) const noexcept {
        if (is_empty()) {
            return other.is_empty() ? Rect{} : other;
        }
        if (other.is_empty()) {
            return *this;
        }
        const float x0 = origin.x < other.origin.x ? origin.x : other.origin.x;
        const float y0 = origin.y < other.origin.y ? origin.y : other.origin.y;
        const float x1 = right() > other.right() ? right() : other.right();
        const float y1 = bottom() > other.bottom() ? bottom() : other.bottom();
        return Rect{Point{x0, y0},
                    Size{x1 - x0, y1 - y0}};
    }

    // Rect shrunk by insets on each edge. Insets that consume the extent
    // in an axis collapse that axis to the empty (zero) extent at the
    // shifted origin; no negative extent is produced.
    constexpr Rect inset(const Insets& insets) const noexcept;

    friend constexpr bool operator==(const Rect& a, const Rect& b) noexcept {
        return a.origin == b.origin && a.size == b.size;
    }
    friend constexpr bool operator!=(const Rect& a, const Rect& b) noexcept {
        return !(a == b);
    }
};

// Per-edge distances in logical units, used to inset content rectangles.
// Valid insets are finite and nonnegative.
struct Insets {
    float left = 0.0F;
    float top = 0.0F;
    float right = 0.0F;
    float bottom = 0.0F;

    constexpr bool is_valid() const noexcept {
        return left >= 0.0F && top >= 0.0F && right >= 0.0F &&
               bottom >= 0.0F &&
               std::isfinite(left) && std::isfinite(top) &&
               std::isfinite(right) && std::isfinite(bottom);
    }
    constexpr float horizontal() const noexcept { return left + right; }
    constexpr float vertical() const noexcept { return top + bottom; }

    friend constexpr bool operator==(const Insets& a, const Insets& b) noexcept {
        return a.left == b.left && a.top == b.top && a.right == b.right &&
               a.bottom == b.bottom;
    }
    friend constexpr bool operator!=(const Insets& a, const Insets& b) noexcept {
        return !(a == b);
    }
};

constexpr Rect Rect::inset(const Insets& insets) const noexcept {
    const float x0 = origin.x + insets.left;
    const float y0 = origin.y + insets.top;
    const float w = size.width - insets.horizontal();
    const float h = size.height - insets.vertical();
    const float w_clamped = w > 0.0F ? w : 0.0F;
    const float h_clamped = h > 0.0F ? h : 0.0F;
    return Rect{Point{x0, y0}, Size{w_clamped, h_clamped}};
}

// Integral pixel extent. Multiplication to a pixel count cannot overflow a
// uint64 for uint32 components; allocation sites that multiply by a byte
// size must perform their own checked arithmetic.
struct PixelSize {
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    constexpr bool is_empty() const noexcept {
        return width == 0 || height == 0;
    }
    constexpr std::uint64_t pixels() const noexcept {
        return std::uint64_t(width) * std::uint64_t(height);
    }

    friend constexpr bool operator==(const PixelSize& a,
                                     const PixelSize& b) noexcept {
        return a.width == b.width && a.height == b.height;
    }
    friend constexpr bool operator!=(const PixelSize& a,
                                     const PixelSize& b) noexcept {
        return !(a == b);
    }
};

// Device pixel scale (pixels per logical unit). Valid scales are finite and
// positive; typical values include fractional scales such as 1.25 and 1.5.
struct Scale {
    float value = 1.0F;

    constexpr bool is_valid() const noexcept {
        return value > 0.0F && std::isfinite(value);
    }

    friend constexpr bool operator==(const Scale& a, const Scale& b) noexcept {
        return a.value == b.value;
    }
    friend constexpr bool operator!=(const Scale& a, const Scale& b) noexcept {
        return !(a == b);
    }
};

// Checked logical-to-pixel extent conversion. Each axis converts
// independently in double precision and rounds half away from zero; a
// product beyond the uint32 pixel range or invalid inputs fail with
// InvalidArgument instead of truncating.
[[nodiscard]] FLUIDO_API Result<PixelSize> to_pixel_size(const Size& logical,
                                                          const Scale& scale);

// Exact inverse conversion, in double precision. Precondition: a valid
// scale; an invalid one propagates non-finite values visibly to the caller.
[[nodiscard]] FLUIDO_API Size to_logical_size(const PixelSize& pixels,
                                               const Scale& scale) noexcept;

} // namespace fluido
