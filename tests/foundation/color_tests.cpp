// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Foundation color tests (IMPLEMENTATION.txt 7.3): sRGB endpoint/midtone
// conversion, premultiplication, transparent-zero policy, encoded
// roundtrips and the premultiplied-encoded input path.

#include "test_harness.hpp"

#include <fluido/foundation/color.hpp>

#include <cmath>

using namespace fluido;

namespace {

void srgb_endpoints_and_midtones() {
    // Endpoints decode exactly: 0 -> 0, 255 -> 1 (alpha is linear).
    const Color black = Color::from_srgb8(0, 0, 0, 255);
    CHECK_EQ(black.red(), 0.0F);
    CHECK_EQ(black.green(), 0.0F);
    CHECK_EQ(black.blue(), 0.0F);
    CHECK_EQ(black.alpha(), 1.0F);
    CHECK(black.is_opaque());

    const Color white = Color::from_srgb8(255, 255, 255, 255);
    CHECK_EQ(white.red(), 1.0F);
    CHECK_EQ(white.green(), 1.0F);
    CHECK_EQ(white.blue(), 1.0F);

    // Midtone 128 decodes to the sRGB value of 0x80 (IEC 61966-2-1):
    // ((0.50196+0.055)/1.055)^2.4 ~= 0.215861, alpha 255 stays 1.
    const Color mid = Color::from_srgb8(128, 128, 128, 255);
    CHECK_NEAR(mid.red(), 0.215861, 1e-5);
    CHECK_NEAR(mid.green(), 0.215861, 1e-5);
    CHECK_NEAR(mid.blue(), 0.215861, 1e-5);

    // Linear-to-encoded midpoint: encode(0.5) ~= 0.73536 -> byte 188.
    const Color half = Color::from_linear(0.5F, 0.5F, 0.5F, 1.0F);
    const Srgb8 encoded = half.to_srgb8();
    CHECK_EQ(encoded.r, 188);
    CHECK_EQ(encoded.g, 188);
    CHECK_EQ(encoded.b, 188);
    CHECK_EQ(encoded.a, 255);

    // A representative accent blue: decode each byte independently.
    const Color accent = Color::from_srgb8(63, 81, 181, 255);
    CHECK_NEAR(accent.red(), 0.0497066, 1e-5);
    CHECK_NEAR(accent.green(), 0.0822827, 1e-5);
    CHECK_NEAR(accent.blue(), 0.4620770, 1e-5);
}

void byte_roundtrip() {
    // decode-then-encode reproduces the original bytes on the 8-bit grid.
    const std::uint8_t samples[]{0, 1, 2, 16, 64, 96, 127, 128, 129, 192,
                                 254, 255};
    for (std::uint8_t r : samples) {
        for (std::uint8_t g : samples) {
            for (std::uint8_t b : samples) {
                const Color c = Color::from_srgb8(r, g, b, 255);
                const Srgb8 out = c.to_srgb8();
                CHECK_EQ(out.r, r);
                CHECK_EQ(out.g, g);
                CHECK_EQ(out.b, b);
                CHECK_EQ(out.a, 255);
            }
        }
    }
}

void premultiplication_and_transparency() {
    // Straight sRGB input premultiplies in linear light.
    const Color half_alpha = Color::from_srgb8(255, 0, 0, 128);
    CHECK_NEAR(half_alpha.red(), 0.5019608, 1e-6);
    CHECK_NEAR(half_alpha.green(), 0.0F, 1e-7);
    CHECK_NEAR(half_alpha.blue(), 0.0F, 1e-7);
    CHECK_NEAR(half_alpha.alpha(), 0.5019608, 1e-6);
    CHECK(!half_alpha.is_opaque());
    CHECK(!half_alpha.is_transparent());

    // Unassociation returns the straight bytes.
    const Srgb8 straight = half_alpha.to_srgb8();
    CHECK_EQ(straight.r, 255);
    CHECK_EQ(straight.g, 0);
    CHECK_EQ(straight.b, 0);
    CHECK_EQ(straight.a, 128);

    // The transparent-zero policy: zero alpha forces zero RGB.
    const Color transparent = Color::from_srgb8(200, 150, 100, 0);
    CHECK(transparent.is_transparent());
    CHECK_EQ(transparent.red(), 0.0F);
    CHECK_EQ(transparent.green(), 0.0F);
    CHECK_EQ(transparent.blue(), 0.0F);
    CHECK_EQ(transparent.alpha(), 0.0F);
    CHECK_EQ(transparent.to_srgb8(), (Srgb8{0, 0, 0, 0}));
    CHECK_EQ(Color{}, Color::from_linear_premultiplied(0.0F, 0.0F, 0.0F, 0.0F));

    // from_linear premultiplies internally; from_linear_premultiplied
    // stores the values as given.
    const Color straight_linear = Color::from_linear(0.2F, 0.4F, 0.8F, 0.5F);
    CHECK_EQ(straight_linear.red(), 0.1F);
    CHECK_EQ(straight_linear.green(), 0.2F);
    CHECK_EQ(straight_linear.blue(), 0.4F);
    const Color premul_linear =
        Color::from_linear_premultiplied(0.1F, 0.2F, 0.4F, 0.5F);
    CHECK_EQ(premul_linear, straight_linear);

    // Premultiplied-encoded input decodes every channel independently.
    const Color premul_encoded =
        Color::from_srgb8_premultiplied(128, 0, 0, 255);
    CHECK_NEAR(premul_encoded.red(), 0.215861, 1e-5);
    CHECK_NEAR(premul_encoded.alpha(), 1.0F, 1e-7);
    CHECK_EQ(premul_encoded.to_srgb8(), (Srgb8{128, 0, 0, 255}));

    // Equality is exact on the four premultiplied channels.
    CHECK_EQ(Color::from_srgb8(10, 20, 30, 40), Color::from_srgb8(10, 20, 30, 40));
    CHECK(!(Color::from_srgb8(10, 20, 30, 40) ==
           Color::from_srgb8(10, 20, 30, 41)));
}

} // namespace

int main() {
    srgb_endpoints_and_midtones();
    byte_roundtrip();
    premultiplication_and_transparency();
    return ::fluido::test::summary("foundation_color_tests");
}
