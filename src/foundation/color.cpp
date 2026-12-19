// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/foundation/color.hpp>

#include <cmath>

namespace fluido {

namespace {

// sRGB electro-optical transfer function (IEC 61966-2-1). The linear
// approximation below the threshold avoids a negative intermediate.
double decode_srgb_channel(double encoded) {
    return encoded <= 0.04045 ? encoded / 12.92
                              : std::pow((encoded + 0.055) / 1.055, 2.4);
}

double encode_srgb_channel(double linear) {
    return linear <= 0.0031308 ? 12.92 * linear
                               : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
}

std::uint8_t encode_byte(double linear) {
    const double encoded = encode_srgb_channel(linear);
    const double scaled = encoded * 255.0 + 0.5;
    if (scaled <= 0.0) {
        return 0;
    }
    if (scaled >= 255.0) {
        return 255;
    }
    return static_cast<std::uint8_t>(scaled);
}

} // namespace

Color Color::from_srgb8(std::uint8_t r, std::uint8_t g, std::uint8_t b,
                        std::uint8_t a) {
    const double alpha = double(a) / 255.0;
    // Alpha is a linear quantity; the RGB channels decode through the
    // sRGB transfer function before premultiplication in linear light.
    const double lr = decode_srgb_channel(double(r) / 255.0) * alpha;
    const double lg = decode_srgb_channel(double(g) / 255.0) * alpha;
    const double lb = decode_srgb_channel(double(b) / 255.0) * alpha;
    return Color(float(lr), float(lg), float(lb), float(alpha));
}

Color Color::from_srgb8_premultiplied(std::uint8_t r, std::uint8_t g,
                                      std::uint8_t b, std::uint8_t a) {
    const double alpha = double(a) / 255.0;
    const double lr = decode_srgb_channel(double(r) / 255.0);
    const double lg = decode_srgb_channel(double(g) / 255.0);
    const double lb = decode_srgb_channel(double(b) / 255.0);
    return Color(float(lr), float(lg), float(lb), float(alpha));
}

Srgb8 Color::to_srgb8() const {
    if (a_ <= 0.0F) {
        // The transparent-zero policy: no RGB survives zero alpha.
        return Srgb8{0, 0, 0, 0};
    }
    const double alpha = double(a_);
    const double r = double(r_) / alpha;
    const double g = double(g_) / alpha;
    const double b = double(b_) / alpha;
    const double alpha_byte = double(a_) * 255.0 + 0.5;
    return Srgb8{encode_byte(r), encode_byte(g), encode_byte(b),
                 static_cast<std::uint8_t>(alpha_byte >= 255.0
                                               ? 255.0
                                               : alpha_byte)};
}

double Color::relative_luminance() const noexcept {
    if (a_ <= 0.0F) {
        // A fully transparent color has no visible luminance.
        return 0.0;
    }
    const double alpha = double(a_);
    // Straight linear channels (the WCAG definition operates on the
    // displayed color, not the premultiplied storage form).
    const double r = double(r_) / alpha;
    const double g = double(g_) / alpha;
    const double b = double(b_) / alpha;
    auto channel = [](double c) noexcept {
        return c < 0.0 ? 0.0 : c > 1.0 ? 1.0 : c;
    };
    return 0.2126 * channel(r) + 0.7152 * channel(g) + 0.0722 * channel(b);
}

double Color::contrast_ratio(const Color& a, const Color& b) noexcept {
    const double l1 = a.relative_luminance();
    const double l2 = b.relative_luminance();
    const double lighter = l1 > l2 ? l1 : l2;
    const double darker = l1 > l2 ? l2 : l1;
    return (lighter + 0.05) / (darker + 0.05);
}

} // namespace fluido
