// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Tuning of the closed-form damped spring: `response` is the undamped
// period T in seconds (smaller is faster) and `damping` is the damping
// ratio zeta (1 arrives without overshoot, lower bounces, higher is
// overdamped). This parameterization matches the reference solver family
// studied in research/motion.txt (RUSTGLASS-SPRING).
struct SpringTuning {
    double response = 0.0;
    double damping = 0.0;

    friend constexpr bool operator==(const SpringTuning& a,
                                     const SpringTuning& b) noexcept {
        return a.response == b.response && a.damping == b.damping;
    }
    friend constexpr bool operator!=(const SpringTuning& a,
                                     const SpringTuning& b) noexcept {
        return !(a == b);
    }
};

// One step of the exact damped-oscillator solution, plus a conservative
// bound on the remaining motion (the settling envelope) in the same
// units as the value.
struct SpringStep {
    double value = 0.0;
    double velocity = 0.0;
    double reach = 0.0;
};

// Closed-form evaluation shared by the solver, the tests and any later
// owner that needs the analytic reference. All three damping regimes are
// exact; dt may be any nonnegative finite interval (the solution is not
// an integration, so a huge step cannot blow up).
[[nodiscard]] FLUIDO_API SpringStep evaluate_spring(double value,
                                                    double velocity,
                                                    double target,
                                                    const SpringTuning& tuning,
                                                    double dt);

// A value that follows its target like a damped spring. The math is the
// closed-form damped oscillator adapted from the MIT/Apache-2.0 licensed
// rust-glass solver (research/motion.txt RUSTGLASS-SPRING), extended with
// the overdamped branch this architecture requires.
//
// A default-constructed spring has not started: its first step snaps to
// the target so nothing animates by accident.
class Spring {
public:
    static constexpr double kDefaultPrecision = 0.002;

    Spring() = default;
    explicit constexpr Spring(double value) noexcept
        : value_(value), started_(true) {}

    constexpr double value() const noexcept { return value_; }
    constexpr double velocity() const noexcept { return velocity_; }
    constexpr bool is_started() const noexcept { return started_; }

    // Sets the resting state (programmatic placement; no animation).
    constexpr void snap(double value) noexcept {
        value_ = value;
        velocity_ = 0.0;
        started_ = true;
    }

    // Moves toward `target` by dt seconds and returns true while the
    // remaining motion still exceeds `precision` (in value units). The
    // step uses the exact solution, so the result is identical at any
    // frame rate; a settled spring snaps to the target exactly.
    [[nodiscard]] FLUIDO_API bool step(double target,
                                      const SpringTuning& tuning, double dt,
                                      double precision = kDefaultPrecision);

private:
    double value_ = 0.0;
    double velocity_ = 0.0;
    bool started_ = false;
};

} // namespace fluido
