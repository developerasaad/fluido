// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Closed-form damped spring solver. Adapted from the MIT/Apache-2.0
// licensed rust-glass solver (pinned revision 92ca11a, MIT holder
// Mohammad Amara 2026; see research/motion.txt RUSTGLASS-SPRING and
// NOTICE section 3) and extended with the exact overdamped branch that
// the reference does not implement. The underdamped/critical forms and
// the settle envelope carry that provenance; the overdamped branch is
// this repository's own extension.

#include <cmath>
#include <limits>

#include <fluido/animation/spring.hpp>

namespace fluido {

namespace {

constexpr double kTau = 6.283185307179586476925287;
constexpr double kE = 2.71828182845904523536;
// Same clamps as the reference: a period floor and a damping floor keep
// the closed forms finite; the ceiling bounds the overdamped branch.
constexpr double kMinResponse = 0.01;
constexpr double kMinDamping = 0.05;
constexpr double kMaxDamping = 10.0;
constexpr double kCriticalEps = 0.001;

} // namespace

SpringStep evaluate_spring(double value, double velocity, double target,
                            const SpringTuning& tuning, double dt) {
    SpringStep step;
    if (!(dt >= 0.0) || !std::isfinite(dt)) {
        // A non-finite or negative step leaves the spring where it is.
        step.value = value;
        step.velocity = velocity;
        step.reach = std::numeric_limits<double>::infinity();
        return step;
    }
    const double response = tuning.response < kMinResponse ? kMinResponse
                                                            : tuning.response;
    const double damping_raw = tuning.damping;
    const double damping =
        damping_raw < kMinDamping ? kMinDamping
        : damping_raw > kMaxDamping ? kMaxDamping
                                    : damping_raw;
    const double omega = kTau / response;
    const double x0 = value - target;
    const double v0 = velocity;

    if (damping > 1.0 + kCriticalEps) {
        // Overdamped: distinct real roots r1 > r2 > 0 of r^2 - 2 z w r +
        // w^2 = 0 (research/motion.txt FLUIDO-SPRING-OVERDAMPED).
        const double root = std::sqrt(damping * damping - 1.0);
        const double r1 = omega * (damping + root);
        const double r2 = omega * (damping - root);
        const double a = (v0 + r2 * x0) / (r2 - r1);
        const double b = (v0 + r1 * x0) / (r1 - r2);
        const double e1 = std::exp(-r1 * dt);
        const double e2 = std::exp(-r2 * dt);
        step.value = a * e1 + b * e2;
        step.velocity = -r1 * a * e1 - r2 * b * e2;
        // |x(t)| <= |a| e^{-r1 t} + |b| e^{-r2 t} for all t >= 0.
        step.reach = std::fabs(a) + std::fabs(b);
        return step;
    }

    if (damping >= 1.0 - kCriticalEps) {
        // Critically damped (the reference's zeta >= 0.999 branch).
        const double c = v0 + omega * x0;
        const double e = std::exp(-omega * dt);
        step.value = (x0 + c * dt) * e;
        step.velocity = (v0 - omega * c * dt) * e;
        // t e^{-w t} peaks at 1 / (e w).
        step.reach = std::fabs(step.value) +
                     std::fabs(step.velocity + omega * step.value) /
                         (kE * omega);
        return step;
    }

    // Underdamped.
    const double omega_d = omega * std::sqrt(1.0 - damping * damping);
    const double e = std::exp(-damping * omega * dt);
    const double b = (v0 + damping * omega * x0) / omega_d;
    step.value = e * (x0 * std::cos(omega_d * dt) + b * std::sin(omega_d * dt));
    step.velocity = e * (v0 * std::cos(omega_d * dt) -
                         (damping * omega * b + omega_d * x0) *
                             std::sin(omega_d * dt));
    step.reach = std::hypot(step.value,
                            (step.velocity + damping * omega * step.value) /
                                omega_d);
    return step;
}

bool Spring::step(double target, const SpringTuning& tuning, double dt,
                  double precision) {
    if (!started_) {
        snap(target);
        return false;
    }
    if (!(precision > 0.0) || !std::isfinite(precision)) {
        precision = kDefaultPrecision;
    }
    const SpringStep stepped =
        evaluate_spring(value_, velocity_, target, tuning, dt);
    if (!std::isfinite(stepped.reach)) {
        // A degenerate tuning leaves the presentation unchanged.
        return true;
    }
    value_ = stepped.value + target;
    velocity_ = stepped.velocity;
    if (stepped.reach < precision) {
        snap(target);
        return false;
    }
    return true;
}

} // namespace fluido
