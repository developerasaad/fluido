// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// SRGB-encoded 8-bit color components as they appear in ordinary image
// data and design palettes.
struct Srgb8 {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 0;

    friend constexpr bool operator==(const Srgb8& a, const Srgb8& b) noexcept {
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }
    friend constexpr bool operator!=(const Srgb8& a, const Srgb8& b) noexcept {
        return !(a == b);
    }
};

// A color in linear light with premultiplied alpha. This is the internal
// color convention of the rendering pipeline: the over blend is
// source + destination * (1 - source alpha), and a fully transparent color
// is exactly zero in every channel. Each factory names the encoding and
// alpha convention of its input explicitly; there is no implicit conversion
// between byte-encoded and linear values.
class Color {
public:
    constexpr Color() = default;

    // Straight-alpha sRGB bytes: decode each channel with the sRGB transfer
    // function, then premultiply by the linear alpha.
    FLUIDO_API static Color from_srgb8(std::uint8_t r, std::uint8_t g,
                                      std::uint8_t b, std::uint8_t a);
    // Premultiplied sRGB bytes: every byte already carries the
    // alpha-weighted value; each channel decodes independently.
    FLUIDO_API static Color from_srgb8_premultiplied(std::uint8_t r,
                                                   std::uint8_t g,
                                                   std::uint8_t b,
                                                   std::uint8_t a);
    // Straight linear channels, premultiplied internally. Components outside
    // [0, 1] are passed through unchanged; callers that consume external
    // input validate at their boundary.
    static constexpr Color from_linear(float r, float g, float b,
                                       float a) noexcept {
        return Color(r * a, g * a, b * a, a);
    }
    // Premultiplied linear channels, stored as given.
    static constexpr Color from_linear_premultiplied(float r, float g,
                                                     float b,
                                                     float a) noexcept {
        return Color(r, g, b, a);
    }

    // Linear premultiplied channels; alpha() is identical in the straight
    // and premultiplied conventions.
    constexpr float red() const noexcept { return r_; }
    constexpr float green() const noexcept { return g_; }
    constexpr float blue() const noexcept { return b_; }
    constexpr float alpha() const noexcept { return a_; }

    // Straight-alpha sRGB bytes: unassociate alpha, encode each channel.
    FLUIDO_API Srgb8 to_srgb8() const;

    // Relative luminance in the WCAG 2.2 sense (design.txt 4.4 adopts it as
    // the measurable instrument): the sRGB-defined weighted sum of the
    // straight linear channels. A fully transparent color has no visible
    // luminance and reads as zero.
    [[nodiscard]] FLUIDO_API double relative_luminance() const noexcept;

    // WCAG 2.2 contrast ratio (L1 + 0.05) / (L2 + 0.05) of two colors by
    // relative luminance; 1 is identical, 21 the black/white extreme.
    [[nodiscard]] FLUIDO_API static double contrast_ratio(
        const Color& a, const Color& b) noexcept;

    constexpr bool is_transparent() const noexcept { return a_ == 0.0F; }
    constexpr bool is_opaque() const noexcept { return a_ == 1.0F; }

    friend constexpr bool operator==(const Color& a, const Color& b) noexcept {
        return a.r_ == b.r_ && a.g_ == b.g_ && a.b_ == b.b_ && a.a_ == b.a_;
    }
    friend constexpr bool operator!=(const Color& a, const Color& b) noexcept {
        return !(a == b);
    }

private:
    constexpr Color(float r, float g, float b, float a) noexcept
        : r_(r), g_(g), b_(b), a_(a) {}

    float r_ = 0.0F;
    float g_ = 0.0F;
    float b_ = 0.0F;
    float a_ = 0.0F;
};

} // namespace fluido
