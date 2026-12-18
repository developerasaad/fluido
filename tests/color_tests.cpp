// Ports of the color unit tests of rust-glass (color.rs).

#include "test_harness.hpp"

#include <fluido/color.hpp>

using namespace fluido;

FLUIDO_TEST(color, hsv_round_trip) {
    const Color colors[] = {
        Color::BLUE(),
        Color::ORANGE(),
        Color::PINK(),
        Color::GREEN(),
        Color::gray(0.4f),
    };
    for (const Color& c : colors) {
        const auto [h, s, v] = c.to_hsv();
        FLUIDO_EXPECT_EQ(Color::from_hsv(h, s, v).to_hex(), c.to_hex());
    }
}

FLUIDO_TEST(color, hex_matches_rgb) {
    // Upstream doctest on Color::hex.
    FLUIDO_EXPECT_EQ(Color::hex(0xFF0000), Color::rgb(1.0f, 0.0f, 0.0f));
}
