// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <cmath>

#include <fluido/animation/animation.hpp>

namespace fluido {

namespace {

constexpr double kMaxDurationSeconds = 60.0;
constexpr double kMinSpringDamping = 0.05;
constexpr double kMaxSpringDamping = 10.0;

bool finite_pair(double a, double b) noexcept {
    return std::isfinite(a) && std::isfinite(b);
}

} // namespace

namespace motion {

AnimationSpec immediate() { return AnimationSpec::immediate().value(); }
AnimationSpec responsive() {
    return AnimationSpec::spring(0.18, 0.90).value();
}
AnimationSpec standard() {
    return AnimationSpec::spring(0.30, 0.94).value();
}
AnimationSpec emphasized() {
    return AnimationSpec::spring(0.36, 0.78).value();
}
AnimationSpec settle() {
    return AnimationSpec::spring(0.25, 1.0).value();
}

AnimationSpec hover_in() {
    return AnimationSpec::duration(DurationCurve::ease_out(), 0.09).value();
}
AnimationSpec hover_out() {
    return AnimationSpec::duration(DurationCurve::ease_in_out(), 0.11).value();
}
AnimationSpec fade_in() {
    return AnimationSpec::duration(DurationCurve::ease_out(), 0.13).value();
}
AnimationSpec fade_out() {
    return AnimationSpec::duration(DurationCurve::ease_in(), 0.11).value();
}
AnimationSpec material_change() {
    return AnimationSpec::duration(DurationCurve::ease_in_out(), 0.15).value();
}
AnimationSpec appearance_change() {
    return AnimationSpec::duration(DurationCurve::ease_in_out(), 0.16).value();
}
AnimationSpec focus_introduction() {
    return AnimationSpec::duration(DurationCurve::ease_out(), 0.08).value();
}
AnimationSpec reduced_feedback() {
    return AnimationSpec::duration(DurationCurve::ease_out(), 0.10).value();
}

} // namespace motion

Result<AnimationSpec> AnimationSpec::spring(double response, double damping) {
    return spring(SpringTuning{response, damping});
}

Result<AnimationSpec> AnimationSpec::spring(SpringTuning tuning) {
    if (!finite_pair(tuning.response, tuning.damping)) {
        return std::unexpected(Error(ErrorCode::InvalidArgument,
                                     "AnimationSpec::spring: response and "
                                     "damping must be finite"));
    }
    if (!(tuning.response > 0.0)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "AnimationSpec::spring: response must be positive"));
    }
    if (tuning.damping < kMinSpringDamping ||
        tuning.damping > kMaxSpringDamping) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "AnimationSpec::spring: damping must be within "
            "0.05..10.0"));
    }
    AnimationSpec spec;
    spec.kind_ = Kind::Spring;
    spec.tuning_ = tuning;
    return spec;
}

Result<AnimationSpec> AnimationSpec::duration(const DurationCurve& curve,
                                             double seconds) {
    if (!curve.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "AnimationSpec::duration: the curve is invalid"));
    }
    if (!std::isfinite(seconds) || !(seconds > 0.0)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "AnimationSpec::duration: seconds must be positive and finite"));
    }
    if (seconds > kMaxDurationSeconds) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "AnimationSpec::duration: seconds must not exceed 60"));
    }
    AnimationSpec spec;
    spec.kind_ = Kind::Duration;
    spec.curve_ = curve;
    spec.duration_seconds_ = seconds;
    return spec;
}

Result<AnimationSpec> AnimationSpec::immediate() {
    AnimationSpec spec;
    spec.kind_ = Kind::Immediate;
    return spec;
}

bool AnimationSpec::is_valid() const noexcept {
    switch (kind_) {
    case Kind::Immediate:
        return true;
    case Kind::Spring:
        return finite_pair(tuning_.response, tuning_.damping) &&
               tuning_.response > 0.0 && tuning_.damping >= kMinSpringDamping &&
               tuning_.damping <= kMaxSpringDamping;
    case Kind::Duration:
        return curve_.is_valid() && std::isfinite(duration_seconds_) &&
               duration_seconds_ > 0.0 && duration_seconds_ <= kMaxDurationSeconds;
    }
    return false;
}

bool operator==(const AnimationSpec& a, const AnimationSpec& b) {
    return a.kind() == b.kind() && a.tuning() == b.tuning() &&
           a.curve() == b.curve() &&
           a.duration_seconds() == b.duration_seconds();
}
bool operator!=(const AnimationSpec& a, const AnimationSpec& b) {
    return !(a == b);
}

} // namespace fluido
