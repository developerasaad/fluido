#include <fluido/animation.hpp>

#include <cmath>

namespace fluido {

namespace {

// Two thirds of pi, as in std::f32::consts::TAU.
constexpr float TAU = 6.283185307179586476925286766559f;
constexpr float E = 2.718281828459045235360287471352f;

/// Rust `f32::clamp`.
inline float clamp(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

}  // namespace

bool Spring::step_within(float target, const Tuning& tuning, float dt, float precision) {
    if (!started_) {
        *this = Spring::make(target);
        return false;
    }
    const float w = TAU / (tuning.response > 0.01f ? tuning.response : 0.01f);
    const float z = clamp(tuning.damping, 0.05f, 1.0f);
    const float x0 = value - target;
    const float v0 = velocity;
    float x;
    float v;
    float reach;
    if (z > 0.999f) {
        const float c = v0 + w * x0;
        const float e = std::exp(-w * dt);
        x = (x0 + c * dt) * e;
        v = (v0 - w * c * dt) * e;
        // From here x(t) = (x + c t) e^(-w t), and t e^(-w t) peaks at
        // 1 / (e w).
        reach = std::abs(x) + std::abs(v + w * x) / (E * w);
    } else {
        const float wd = w * std::sqrt(1.0f - z * z);
        const float e = std::exp(-z * w * dt);
        const float s = std::sin(wd * dt);
        const float c = std::cos(wd * dt);
        const float b = (v0 + z * w * x0) / wd;
        x = e * (x0 * c + b * s);
        v = e * (v0 * c - (z * w * b + wd * x0) * s);
        // The envelope of the oscillation from here on.
        reach = std::hypot(x, (v + z * w * x) / wd);
    }
    value = target + x;
    velocity = v;
    if (reach < precision) {
        value = target;
        velocity = 0.0f;
        return false;
    }
    return true;
}

}  // namespace fluido
