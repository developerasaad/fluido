// Springs. Everything that moves in the framework runs on a spring, so a
// motion can be interrupted or retargeted at any time without a jump.
//
// Most code animates through `Context::animate`, which stores the spring for
// you. Use `Spring` directly when you keep the state yourself.

#pragma once

#include <cmath>
#include <cstdint>

#include <fluido/geometry.hpp>

namespace fluido {

/// Precision for positions and sizes in points: under three hundredths of a
/// pixel at any scale. (Internal, shared by the widgets.)
inline constexpr float POINTS = 0.01f;

/// How a spring moves, in the SwiftUI convention.
///
/// `response` is the period of the undamped spring in seconds: smaller is
/// faster. `damping` is the damping ratio: 1 arrives without overshoot, lower
/// values bounce.
struct Tuning {
    /// Period of the undamped spring, in seconds.
    float response = 0.38f;
    /// Damping ratio. 1 is critically damped.
    float damping = 0.86f;

    /// Creates a tuning from a response in seconds and a damping ratio.
    static constexpr Tuning make(float response, float damping) { return Tuning{response, damping}; }

    /// Fast and without overshoot. For color and opacity.
    static constexpr Tuning SNAP() { return make(0.22f, 1.0f); }
    /// The default for position and size.
    static constexpr Tuning SMOOTH() { return make(0.38f, 0.86f); }
    /// Lifts, presses and stretches.
    static constexpr Tuning PRESS() { return make(0.36f, 0.62f); }
    /// A clear wobble, for menus and drops.
    static constexpr Tuning BOUNCY() { return make(0.48f, 0.68f); }
};

/// A value that follows its target like a damped spring.
///
/// The first step of a default-constructed spring jumps straight to the
/// target, so a widget never animates in from zero by accident.
///
/// The step uses the exact solution of the damped oscillator, so the result
/// is the same at any frame rate and a long frame cannot make it unstable.
/// The spring stops once the rest of its motion stays within `PRECISION` of
/// the target.
struct Spring {
    /// Current value.
    float value = 0.0f;
    /// Current velocity, in units per second.
    float velocity = 0.0f;

    Spring() = default;

    /// How close `step` comes to the target before it stops: half a step of
    /// an 8 bit color for values from 0 to 1, such as opacity, and a few
    /// thousandths of a pixel for positions in points.
    static constexpr float PRECISION = 0.002f;

    /// Creates a spring resting at `value`.
    static constexpr Spring make(float v) { return Spring(v, 0.0f, true); }

    /// Moves towards `target` by `dt` seconds and returns `true` while still
    /// moving.
    bool step(float target, const Tuning& tuning, float dt) {
        return step_within(target, tuning, dt, PRECISION);
    }

    /// Like `step`, but stops once the rest of the motion stays within
    /// `precision` of the target, in the units of the value. Use it for
    /// values whose units are large, such as a speed in points per second,
    /// so the window goes idle as soon as nothing visible moves.
    bool step_within(float target, const Tuning& tuning, float dt, float precision);

    /// Jumps to `value` and stops.
    void set(float value_) { *this = make(value_); }

    friend constexpr bool operator==(const Spring& a, const Spring& b) {
        return a.value == b.value && a.velocity == b.velocity && a.started_ == b.started_;
    }

  private:
    constexpr Spring(float v, float vel, bool started)
        : value(v), velocity(vel), started_(started) {}

    bool started_ = false;
};

/// Two springs, one per axis.
struct Spring2d {
    /// Spring of the x axis.
    Spring x;
    /// Spring of the y axis.
    Spring y;

    /// Creates a spring resting at `value`.
    static constexpr Spring2d make(const Vec2& value) {
        return Spring2d{Spring::make(value.x), Spring::make(value.y)};
    }

    /// Current value.
    Vec2 value() const { return vec2(x.value, y.value); }
    /// Current velocity, in units per second.
    Vec2 velocity() const { return vec2(x.velocity, y.velocity); }

    /// Moves towards `target` and returns `true` while still moving. See
    /// `Spring::step`.
    bool step(const Vec2& target, const Tuning& tuning, float dt) {
        return x.step(target.x, tuning, dt) | y.step(target.y, tuning, dt);
    }

    /// Like `step`, with a precision. See `Spring::step_within`.
    bool step_within(const Vec2& target, const Tuning& tuning, float dt, float precision) {
        return x.step_within(target.x, tuning, dt, precision)
             | y.step_within(target.y, tuning, dt, precision);
    }

    /// Jumps to `value` and stops.
    void set(const Vec2& value) { *this = make(value); }
};

/// A rectangle whose center and size move on separate springs. Surfaces that
/// change shape use it, which gives them their liquid look.
struct SpringRect {
    /// Spring of the center.
    Spring2d center;
    /// Spring of the size.
    Spring2d size;

    /// Creates a spring resting at `rect`.
    static SpringRect make(const Rect& rect) {
        return SpringRect{Spring2d::make(rect.center()), Spring2d::make(rect.size())};
    }

    /// Moves towards `target` and returns `true` while still moving.
    bool step(const Rect& target, const Tuning& center_tuning, const Tuning& size_tuning, float dt) {
        return center.step(target.center(), center_tuning, dt)
             | size.step(target.size(), size_tuning, dt);
    }

    /// Like `step`, with a precision in points. See `Spring::step_within`.
    bool step_within(
        const Rect& target,
        const Tuning& center_tuning,
        const Tuning& size_tuning,
        float dt,
        float precision) {
        return center.step_within(target.center(), center_tuning, dt, precision)
             | size.step_within(target.size(), size_tuning, dt, precision);
    }

    /// Current rectangle.
    Rect rect() const {
        return Rect::from_center_size(center.value(), size.value().max(Vec2::splat(1.0f)));
    }
};

}  // namespace fluido
