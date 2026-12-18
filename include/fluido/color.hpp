// Colors.
//
// Components are not premultiplied and are stored in the sRGB encoding.
// Blending happens in that same space, like desktop compositors and Core
// Animation do.

#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <tuple>
#include <utility>

namespace fluido {

/// An RGBA color with components from 0 to 1, in the sRGB encoding.
struct Color {
    /// Red, 0 to 1.
    float r = 0.0f;
    /// Green, 0 to 1.
    float g = 0.0f;
    /// Blue, 0 to 1.
    float b = 0.0f;
    /// Opacity, 0 to 1.
    float a = 0.0f;

    /// Fully transparent black.
    static constexpr Color TRANSPARENT() { return Color{0.0f, 0.0f, 0.0f, 0.0f}; }
    /// Opaque white.
    static constexpr Color WHITE() { return Color{1.0f, 1.0f, 1.0f, 1.0f}; }
    /// Opaque black.
    static constexpr Color BLACK() { return Color{0.0f, 0.0f, 0.0f, 1.0f}; }
    /// The system blue. The default accent color.
    static constexpr Color BLUE() { return hex(0x0A84FF); }
    /// The system green.
    static constexpr Color GREEN() { return hex(0x34C759); }
    /// The system red.
    static constexpr Color RED() { return hex(0xFF3B30); }
    /// The system orange.
    static constexpr Color ORANGE() { return hex(0xFF9500); }
    /// The system yellow.
    static constexpr Color YELLOW() { return hex(0xFFCC00); }
    /// The system pink.
    static constexpr Color PINK() { return hex(0xFF2D6F); }
    /// The system purple.
    static constexpr Color PURPLE() { return hex(0xAF52DE); }
    /// The system teal.
    static constexpr Color TEAL() { return hex(0x30B0C7); }
    /// The system indigo.
    static constexpr Color INDIGO() { return hex(0x5856D6); }

    /// Creates a color from red, green, blue and opacity.
    static constexpr Color rgba(float r, float g, float b, float a) { return Color{r, g, b, a}; }
    /// Creates an opaque color from red, green and blue.
    static constexpr Color rgb(float r, float g, float b) { return Color{r, g, b, 1.0f}; }

    /// Creates an opaque color from a `0xRRGGBB` value.
    static constexpr Color hex(std::uint32_t rgb) {
        return Color{
            static_cast<float>((rgb >> 16) & 255) / 255.0f,
            static_cast<float>((rgb >> 8) & 255) / 255.0f,
            static_cast<float>(rgb & 255) / 255.0f,
            1.0f};
    }

    /// Creates an opaque gray, from 0 (black) to 1 (white).
    static constexpr Color gray(float level) { return Color{level, level, level, 1.0f}; }

    /// Creates black with the given opacity.
    static constexpr Color black(float alpha) { return Color{0.0f, 0.0f, 0.0f, alpha}; }
    /// Creates white with the given opacity.
    static constexpr Color white(float alpha) { return Color{1.0f, 1.0f, 1.0f, alpha}; }

    /// Returns the color with its opacity replaced.
    constexpr Color alpha(float new_alpha) const {
        return Color{r, g, b, new_alpha};
    }

    /// Returns the color with its opacity multiplied by `factor`.
    constexpr Color fade(float factor) const { return Color{r, g, b, a * factor}; }

    /// Mixes towards `other`: `t` = 0 gives `*this`, 1 gives `other`.
    constexpr Color lerp(const Color& other, float t) const {
        return Color{
            r + (other.r - r) * t,
            g + (other.g - g) * t,
            b + (other.b - b) * t,
            a + (other.a - a) * t};
    }

    /// Returns the perceived brightness, from 0 to 1.
    constexpr float luma() const { return 0.299f * r + 0.587f * g + 0.114f * b; }

    /// Returns `[r, g, b, a]`.
    constexpr std::array<float, 4> to_array() const { return {r, g, b, a}; }

    /// Returns the color as `0xRRGGBB`, without opacity.
    std::uint32_t to_hex() const {
        const auto byte = [](float v) {
            const float c = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
            return static_cast<std::uint32_t>(std::round(c * 255.0f)) & 255u;
        };
        return (byte(r) << 16) | (byte(g) << 8) | byte(b);
    }

    /// Creates an opaque color from hue, saturation and value, each 0 to 1.
    static Color from_hsv(float hue, float saturation, float value);

    /// Returns hue, saturation and value, each 0 to 1.
    std::tuple<float, float, float> to_hsv() const;

    friend constexpr bool operator==(const Color& x, const Color& y) {
        return x.r == y.r && x.g == y.g && x.b == y.b && x.a == y.a;
    }
    friend constexpr bool operator!=(const Color& x, const Color& y) { return !(x == y); }
};

}  // namespace fluido
