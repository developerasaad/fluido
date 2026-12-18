#include <fluido/color.hpp>

#include <cmath>

namespace fluido {

namespace {

/// Rust `f32::rem_euclid`: the remainder with the sign of the divisor.
float rem_euclid(float a, float b) {
    const float r = std::fmod(a, b);
    return r < 0.0f ? r + b : r;
}

}  // namespace

Color Color::from_hsv(float hue, float saturation, float value) {
    const float s = saturation;
    const float v = value;
    const float h = rem_euclid(hue, 1.0f) * 6.0f;
    const float i = std::floor(h);
    const float f = h - i;
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - s * f);
    const float t = v * (1.0f - s * (1.0f - f));
    switch (static_cast<int>(i)) {
        case 0: return Color::rgb(v, t, p);
        case 1: return Color::rgb(q, v, p);
        case 2: return Color::rgb(p, v, t);
        case 3: return Color::rgb(p, q, v);
        case 4: return Color::rgb(t, p, v);
        default: return Color::rgb(v, p, q);
    }
}

std::tuple<float, float, float> Color::to_hsv() const {
    const float max = r > g ? (r > b ? r : b) : (g > b ? g : b);
    const float min = r < g ? (r < b ? r : b) : (g < b ? g : b);
    const float d = max - min;
    float h = 0.0f;
    if (d >= 1e-5f) {
        if (max == r) {
            h = rem_euclid((g - b) / d, 6.0f) / 6.0f;
        } else if (max == g) {
            h = ((b - r) / d + 2.0f) / 6.0f;
        } else {
            h = ((r - g) / d + 4.0f) / 6.0f;
        }
    }
    const float s = max < 1e-5f ? 0.0f : d / max;
    return {h, s, max};
}

}  // namespace fluido
