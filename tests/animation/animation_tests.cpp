// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Animation domain tests (IMPLEMENTATION.txt 9.3): the closed-form spring
// against an independent numeric integration reference across all three
// damping regimes, frame-rate independence, retarget velocity
// preservation, settling tolerances and envelope bounds; the duration
// curves; the specification checks; the timeline under irregular and
// interrupted sampling; and the transaction's coalescing, nesting
// precedence and reduced-motion resolution.

#include "test_harness.hpp"

#include <cmath>
#include <vector>

#include <fluido/animation/animation.hpp>
#include <fluido/animation/curve.hpp>
#include <fluido/animation/spring.hpp>

using namespace fluido;

namespace {

// Independent reference: fine fixed-step RK4 integration of the
// damped oscillator x'' = -2 z w x' - w^2 x.
double rk4_position(double x0, double v0, SpringTuning tuning, double t,
                    double step) {
    double x = x0;
    double v = v0;
    const double response = std::max(tuning.response, 0.01);
    const double zeta = std::clamp(tuning.damping, 0.05, 10.0);
    const double omega = 6.283185307179586476925287 / response;
    const auto acceleration = [zeta, omega](double pos, double vel) {
        return -2.0 * zeta * omega * vel - omega * omega * pos;
    };
    for (double time = 0.0; time < t + 1e-12; time += step) {
        const double h = std::min(step, t - time);
        if (h <= 0.0) {
            break;
        }
        const double dx1 = v;
        const double dv1 = acceleration(x, v);
        const double dx2 = v + 0.5 * h * dv1;
        const double dv2 = acceleration(x + 0.5 * h * dx1, v + 0.5 * h * dv1);
        const double dx3 = v + 0.5 * h * dv2;
        const double dv3 = acceleration(x + 0.5 * h * dx2, v + 0.5 * h * dv2);
        const double dx4 = v + h * dv3;
        const double dv4 = acceleration(x + h * dx3, v + h * dv3);
        x += h / 6.0 * (dx1 + 2.0 * dx2 + 2.0 * dx3 + dx4);
        v += h / 6.0 * (dv1 + 2.0 * dv2 + 2.0 * dv3 + dv4);
    }
    return x;
}

void spring_closed_form_matches_integration() {
    const SpringTuning cases[] = {
        {0.30, 0.94},  // standard: underdamped near critical
        {0.18, 0.90},  // responsive
        {0.36, 0.78},  // emphasized: clearly underdamped
        {0.25, 1.0},   // settle: critical
        {0.25, 1.5},   // overdamped
        {0.40, 3.0},   // strongly overdamped
    };
    for (const SpringTuning tuning : cases) {
        const SpringStep step =
            evaluate_spring(10.0, 4.0, 0.0, tuning, 0.5);
        const double reference = rk4_position(10.0, 4.0, tuning, 0.5, 1e-5);
        CHECK_NEAR(step.value, reference, 2e-3);
    }
}

void spring_frame_rate_independence() {
    // The closed form is not an integration: stepping one 60 Hz frame
    // equals four 240 Hz frames exactly.
    const SpringTuning tuning{0.30, 0.94};
    const SpringStep one = evaluate_spring(5.0, 0.0, 0.0, tuning, 1.0 / 60.0);
    const SpringStep quarter =
        evaluate_spring(5.0, 0.0, 0.0, tuning, 1.0 / 240.0);
    const SpringStep composed =
        evaluate_spring(quarter.value, quarter.velocity, 0.0, tuning,
                        3.0 / 240.0);
    CHECK_NEAR(one.value, composed.value, 1e-6);
    CHECK_NEAR(one.velocity, composed.velocity, 1e-6);
}

void spring_huge_step_survives() {
    const SpringTuning tuning{0.30, 0.94};
    const SpringStep huge = evaluate_spring(5.0, 0.0, 0.0, tuning, 5.0);
    CHECK(std::isfinite(huge.value));
    CHECK(std::fabs(huge.value) < 1e-3);
    CHECK(std::fabs(huge.velocity) < 1e-3);
    CHECK(huge.reach < 1e-3);
}

void spring_first_step_snaps_and_settles() {
    Spring spring;
    CHECK(!spring.is_started());
    CHECK(!spring.step(7.0, {0.30, 0.94}, 1.0 / 60.0));
    CHECK_EQ(spring.value(), 7.0);
    CHECK_EQ(spring.velocity(), 0.0);

    // A started spring settles exactly at the target with velocity zero.
    Spring moving(0.0);
    bool animating = true;
    int steps = 0;
    while (animating && steps < 5000) {
        animating = moving.step(120.0, {0.30, 0.94}, 1.0 / 60.0, 0.1);
        ++steps;
    }
    CHECK(!animating);
    CHECK_EQ(moving.value(), 120.0);
    CHECK_EQ(moving.velocity(), 0.0);
}

void spring_envelope_bounds_future_motion() {
    // The reported reach bounds the absolute position from any state.
    const SpringTuning tuning{0.36, 0.78};
    double x = 1.0;
    double v = 0.0;
    double peak = 0.0;
    for (int i = 0; i < 600; ++i) {
        const SpringStep step = evaluate_spring(x, v, 0.0, tuning, 1.0 / 60.0);
        x = step.value;
        v = step.velocity;
        peak = std::max(peak, std::fabs(x));
    }
    const SpringStep initial = evaluate_spring(1.0, 0.0, 0.0, tuning, 0.0);
    CHECK(peak <= initial.reach + 1e-9);
}

void spring_overdamped_never_overshoots() {
    for (const double zeta : {1.001, 1.2, 2.0, 5.0}) {
        double x = 1.0;
        double v = 0.0;
        double peak = 0.0;
        for (int i = 0; i < 2000; ++i) {
            const SpringStep step =
                evaluate_spring(x, v, 0.0, {0.30, zeta}, 1.0 / 240.0);
            x = step.value;
            v = step.velocity;
            peak = std::max(peak, x);
        }
        CHECK(peak <= 1.0 + 1e-6);
        CHECK(std::fabs(x) < 1e-4);
    }
}

void spring_retarget_preserves_velocity() {
    // Retargeting keeps the state exactly: the solution toward the new
    // rest position starts from the same absolute value and velocity, so
    // the presentation continues without a jump or a velocity reset.
    // (evaluate_spring returns positions relative to the target.)
    const SpringTuning tuning{0.30, 0.94};
    const SpringStep first = evaluate_spring(0.0, 0.0, 100.0, tuning, 0.1);
    CHECK(first.velocity > 0.0);
    const double absolute = 100.0 + first.value;
    const SpringStep at_retarget =
        evaluate_spring(absolute, first.velocity, 50.0, tuning, 0.0);
    CHECK_EQ(at_retarget.value + 50.0, absolute);
    CHECK_EQ(at_retarget.velocity, first.velocity);
    // Stepping from the carried state once by dt equals the zero-step
    // followed by the same step: the state carries through exactly.
    const SpringStep stepped =
        evaluate_spring(absolute, first.velocity, 50.0, tuning, 0.1);
    const SpringStep resumed = evaluate_spring(
        at_retarget.value + 50.0, at_retarget.velocity, 50.0, tuning, 0.1);
    CHECK_NEAR(stepped.value, resumed.value, 1e-12);
    CHECK_NEAR(stepped.velocity, resumed.velocity, 1e-12);
}

void curves_endpoints_and_monotonicity() {
    CHECK_EQ(DurationCurve::linear().evaluate(0.0), 0.0);
    CHECK_EQ(DurationCurve::linear().evaluate(1.0), 1.0);
    CHECK_EQ(DurationCurve::ease_in().evaluate(1.0), 1.0);
    CHECK_EQ(DurationCurve::ease_out().evaluate(1.0), 1.0);
    CHECK_EQ(DurationCurve::ease_in_out().evaluate(1.0), 1.0);

    const DurationCurve curves[] = {
        DurationCurve::linear(), DurationCurve::ease_in(),
        DurationCurve::ease_out(), DurationCurve::ease_in_out(),
        DurationCurve::cubic_bezier(0.2F, 0.8F, 0.4F, 1.0F)};
    for (const DurationCurve& curve : curves) {
        double previous = curve.evaluate(0.0);
        for (double p = 0.05; p <= 1.0; p += 0.05) {
            const double value = curve.evaluate(p);
            CHECK(value >= previous - 1e-9);
            CHECK(value >= -1e-6);
            CHECK(value <= 1.0 + 1e-6);
            previous = value;
        }
        CHECK_NEAR(curve.evaluate(0.5), 0.5, 0.5); // in range
    }
    // Custom bezier endpoints and invertible control range.
    CHECK_NEAR(DurationCurve::cubic_bezier(0.42F, 0.0F, 0.58F, 1.0F)
                   .evaluate(0.0),
               0.0, 1e-12);
    CHECK_NEAR(DurationCurve::cubic_bezier(0.42F, 0.0F, 0.58F, 1.0F)
                   .evaluate(1.0),
               1.0, 1e-12);
    CHECK(!DurationCurve::cubic_bezier(1.2F, 0.0F, 0.58F, 1.0F).is_valid());
    CHECK(DurationCurve::cubic_bezier(0.42F, -0.2F, 0.58F, 1.0F).is_valid());
}

void animation_spec_validation_and_presets() {
    CHECK(AnimationSpec::spring(0.18, 0.90).has_value());
    CHECK(!AnimationSpec::spring(0.0, 0.9).has_value());
    CHECK(!AnimationSpec::spring(0.2, 0.0).has_value());
    CHECK(!AnimationSpec::spring(std::nan("1"), 0.9).has_value());
    CHECK(!AnimationSpec::spring(0.2, 11.0).has_value());
    CHECK(AnimationSpec::duration(DurationCurve::ease_out(), 0.09).has_value());
    CHECK(!AnimationSpec::duration(DurationCurve::ease_out(), 0.0).has_value());
    CHECK(!AnimationSpec::duration(DurationCurve::ease_out(), 61.0).has_value());

    CHECK(motion::responsive().is_valid());
    CHECK_EQ(motion::responsive().tuning().response, 0.18);
    CHECK_EQ(motion::responsive().tuning().damping, 0.90);
    CHECK_EQ(motion::standard().tuning().response, 0.30);
    CHECK_EQ(motion::standard().tuning().damping, 0.94);
    CHECK_EQ(motion::emphasized().tuning().response, 0.36);
    CHECK_EQ(motion::emphasized().tuning().damping, 0.78);
    CHECK_EQ(motion::settle().tuning().response, 0.25);
    CHECK_EQ(motion::settle().tuning().damping, 1.0);
    CHECK_EQ(motion::immediate().kind(), AnimationSpec::Kind::Immediate);
    CHECK_NEAR(motion::hover_in().duration_seconds(), 0.09, 1e-9);
    CHECK_NEAR(motion::hover_out().duration_seconds(), 0.11, 1e-9);
    CHECK_NEAR(motion::fade_in().duration_seconds(), 0.13, 1e-9);
    CHECK_NEAR(motion::focus_introduction().duration_seconds(), 0.08, 1e-9);
}

MonotonicTime t(double seconds) {
    return MonotonicTime::from_nanoseconds(
        std::int64_t(seconds * 1e9));
}

const AnimationTarget kTarget{42, 1};

void timeline_retarget_and_completion() {
    Timeline timeline;
    timeline.track(kTarget, AnimatedProperty::PositionX, 0.0);
    timeline.set_target(kTarget, AnimatedProperty::PositionX, 100.0,
                        motion::standard());
    timeline.advance(t(0.0));
    CHECK(timeline.is_animating(kTarget, AnimatedProperty::PositionX));

    // Irregular sampling: one big step then two tiny ones.
    timeline.advance(t(0.2));
    const double midway = timeline.state(kTarget, AnimatedProperty::PositionX).value;
    CHECK(midway > 0.0);
    CHECK(midway < 100.0);
    timeline.advance(t(0.21));
    timeline.advance(t(0.3));

    // Retarget mid-flight: the current presentation becomes the start of
    // the new motion and the velocity carries.
    timeline.set_target(kTarget, AnimatedProperty::PositionX, 60.0,
                        motion::standard());
    timeline.advance(t(0.31));
    const AnimationState state =
        timeline.state(kTarget, AnimatedProperty::PositionX);
    CHECK(state.animating);
    CHECK(state.value < 100.0);

    // Settle out and drain exactly one completion per channel.
    for (int i = 0; i < 4000; ++i) {
        timeline.advance(t(0.31 + double(i + 1) / 60.0));
    }
    CHECK(!timeline.has_active_channels());
    CHECK_NEAR(
        timeline.state(kTarget, AnimatedProperty::PositionX).value, 60.0,
        1e-9);
    const std::vector<AnimationCompletion> completions =
        timeline.take_completions();
    CHECK_EQ(completions.size(), std::size_t(1));
    CHECK_EQ(completions[0].target, kTarget);
    CHECK(timeline.take_completions().empty());

    // No deadline when nothing animates: the host stops waking.
    CHECK(!timeline.next_deadline().has_value());
}

void timeline_duration_channel_and_immediate() {
    Timeline timeline;
    timeline.track(kTarget, AnimatedProperty::Opacity, 0.0);
    timeline.set_target(kTarget, AnimatedProperty::Opacity, 1.0,
                        motion::fade_in());
    timeline.advance(t(0.0));
    timeline.advance(t(0.065));
    const double half = timeline.state(kTarget, AnimatedProperty::Opacity).value;
    CHECK(half > 0.0);
    CHECK(half < 1.0);
    // The duration deadline is exact.
    const std::optional<MonotonicTime> deadline = timeline.next_deadline();
    CHECK(deadline.has_value());
    CHECK_NEAR((deadline.value() - t(0.065)).to_seconds(), 0.065, 1e-6);
    timeline.advance(t(0.13));
    CHECK(!timeline.is_animating(kTarget, AnimatedProperty::Opacity));
    CHECK_NEAR(timeline.state(kTarget, AnimatedProperty::Opacity).value, 1.0,
               1e-9);
    // The settled fade produced exactly one completion.
    CHECK_EQ(timeline.take_completions().size(), std::size_t(1));

    // Immediate placement completes at once through the completion list.
    timeline.set_target(kTarget, AnimatedProperty::Opacity, 0.2,
                        AnimationSpec::immediate().value());
    CHECK_NEAR(timeline.state(kTarget, AnimatedProperty::Opacity).value, 0.2,
               1e-9);
    const std::vector<AnimationCompletion> completions =
        timeline.take_completions();
    CHECK_EQ(completions.size(), std::size_t(1));
}

void timeline_deadline_estimates_exist_while_active() {
    Timeline timeline;
    timeline.track(kTarget, AnimatedProperty::Width, 0.0);
    timeline.set_target(kTarget, AnimatedProperty::Width, 50.0,
                        motion::standard());
    timeline.advance(t(0.0));
    const std::optional<MonotonicTime> deadline = timeline.next_deadline();
    CHECK(deadline.has_value());
    CHECK(deadline.value() > t(0.0));
}

void transaction_coalescing_and_precedence() {
    Timeline timeline;
    timeline.track(kTarget, AnimatedProperty::PositionX, 0.0);
    timeline.track(kTarget, AnimatedProperty::Opacity, 1.0);

    AnimationTransaction transaction;
    transaction.set_default_spec(motion::standard());
    transaction.change(kTarget, AnimatedProperty::PositionX, 10.0);
    transaction.change(kTarget, AnimatedProperty::PositionX, 30.0); // wins
    transaction.change(kTarget, AnimatedProperty::Opacity, 0.5,
                        motion::fade_out()); // explicit spec
    transaction.commit(timeline);
    timeline.advance(t(0.0));
    // The coalesced target is the last one; the fade runs its duration.
    CHECK(timeline.is_animating(kTarget, AnimatedProperty::PositionX));
    CHECK(timeline.is_animating(kTarget, AnimatedProperty::Opacity));
    for (int i = 0; i < 2000; ++i) {
        timeline.advance(t(double(i + 1) / 60.0));
    }
    CHECK_NEAR(
        timeline.state(kTarget, AnimatedProperty::PositionX).value, 30.0,
        1e-9);
    CHECK_NEAR(timeline.state(kTarget, AnimatedProperty::Opacity).value, 0.5,
               1e-9);
}

void transaction_reduced_motion() {
    Timeline timeline;
    timeline.track(kTarget, AnimatedProperty::Width, 100.0);
    timeline.track(kTarget, AnimatedProperty::Opacity, 0.0);

    AnimationTransaction transaction;
    transaction.set_default_spec(motion::emphasized());
    transaction.change(kTarget, AnimatedProperty::Width, 200.0);
    // Opacity feedback carries an explicit duration spec; under reduced
    // motion it survives clamped to at most 0.1 s.
    transaction.change(kTarget, AnimatedProperty::Opacity, 1.0,
                       motion::fade_in());
    transaction.commit(timeline, MotionReduction::Reduced);
    // Spatial movement resolves to immediate placement; opacity feedback
    // survives clamped to at most 0.1 s.
    CHECK_NEAR(timeline.state(kTarget, AnimatedProperty::Width).value, 200.0,
               1e-9);
    CHECK(!timeline.is_animating(kTarget, AnimatedProperty::Width));
    CHECK(timeline.is_animating(kTarget, AnimatedProperty::Opacity));
    timeline.advance(t(0.0));
    timeline.advance(t(0.12));
    CHECK_NEAR(timeline.state(kTarget, AnimatedProperty::Opacity).value, 1.0,
               1e-9);
}

void transaction_nested_precedence() {
    // Inner explicit spec overrides the outer default for its own change.
    Timeline timeline;
    timeline.track(kTarget, AnimatedProperty::Height, 0.0);
    AnimationTransaction outer;
    outer.set_default_spec(motion::emphasized());
    outer.change(kTarget, AnimatedProperty::Height, 10.0);
    AnimationTransaction inner;
    inner.change(kTarget, AnimatedProperty::Height, 10.0,
                 AnimationSpec::immediate().value());
    inner.commit(timeline);
    outer.commit(timeline);
    // The inner committed the channel to its target immediately; the outer
    // commit retargets it (last wins on the timeline) with its default
    // spec, which restarts motion from the current presentation.
    CHECK(timeline.is_animating(kTarget, AnimatedProperty::Height));
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    spring_closed_form_matches_integration();
    spring_frame_rate_independence();
    spring_huge_step_survives();
    spring_first_step_snaps_and_settles();
    spring_envelope_bounds_future_motion();
    spring_overdamped_never_overshoots();
    spring_retarget_preserves_velocity();
    curves_endpoints_and_monotonicity();
    animation_spec_validation_and_presets();
    timeline_retarget_and_completion();
    timeline_duration_channel_and_immediate();
    timeline_deadline_estimates_exist_while_active();
    transaction_coalescing_and_precedence();
    transaction_reduced_motion();
    transaction_nested_precedence();
    return ::fluido::test::summary("animation_tests");
}
