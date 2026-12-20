// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <fluido/foundation/error.hpp>
#include <fluido/foundation/time.hpp>

#include <fluido/animation/curve.hpp>
#include <fluido/animation/spring.hpp>

namespace fluido {

class AnimationSpec;

// Semantic motion presets of DESIGN.txt 11.2 (Fluido original values):
// response is the undamped period in seconds, damping the ratio.
namespace motion {

// No transition: the model target becomes the presentation immediately.
[[nodiscard]] FLUIDO_API AnimationSpec immediate();
// Small pointer press/toggle feedback.
[[nodiscard]] FLUIDO_API AnimationSpec responsive();
// Ordinary property/layout transitions.
[[nodiscard]] FLUIDO_API AnimationSpec standard();
// Explicit meaningful shape/selection movement.
[[nodiscard]] FLUIDO_API AnimationSpec emphasized();
// Release/return with near-critical settling, no overshoot.
[[nodiscard]] FLUIDO_API AnimationSpec settle();

// Duration-based presets of DESIGN.txt 11.2 (seconds, shared curves):
// hover tone 0.09 in / 0.11 out, fade 0.13 show / 0.11 hide, material and
// tint protection 0.12..0.18, global appearance 0.16, focus at most 0.08,
// reduced-motion feedback at most 0.10.
[[nodiscard]] FLUIDO_API AnimationSpec hover_in();
[[nodiscard]] FLUIDO_API AnimationSpec hover_out();
[[nodiscard]] FLUIDO_API AnimationSpec fade_in();
[[nodiscard]] FLUIDO_API AnimationSpec fade_out();
[[nodiscard]] FLUIDO_API AnimationSpec material_change();
[[nodiscard]] FLUIDO_API AnimationSpec appearance_change();
[[nodiscard]] FLUIDO_API AnimationSpec focus_introduction();
[[nodiscard]] FLUIDO_API AnimationSpec reduced_feedback();

} // namespace motion

// A checked animation specification: a spring (response/damping) or a
// duration curve of bounded seconds. The factories reject non-finite
// values, nonpositive response/duration and out-of-range damping.
class AnimationSpec {
public:
    enum class Kind {
        Immediate,
        Spring,
        Duration,
    };

    [[nodiscard]] FLUIDO_API static Result<AnimationSpec> spring(
        double response, double damping);
    [[nodiscard]] FLUIDO_API static Result<AnimationSpec> spring(
        SpringTuning tuning);
    [[nodiscard]] FLUIDO_API static Result<AnimationSpec> duration(
        const DurationCurve& curve, double seconds);
    [[nodiscard]] FLUIDO_API static Result<AnimationSpec> immediate();

    Kind kind() const noexcept { return kind_; }
    const SpringTuning& tuning() const noexcept { return tuning_; }
    const DurationCurve& curve() const noexcept { return curve_; }
    double duration_seconds() const noexcept { return duration_seconds_; }

    FLUIDO_API bool is_valid() const noexcept;

    friend bool operator==(const AnimationSpec& a, const AnimationSpec& b);
    friend bool operator!=(const AnimationSpec& a, const AnimationSpec& b);

private:
    Kind kind_ = Kind::Immediate;
    SpringTuning tuning_{};
    DurationCurve curve_{};
    double duration_seconds_ = 0.0;
};

// Typed target identity of one animated object. It is an opaque checked
// handle (token + generation), not a pointer: the Runtime mints it for
// real views later, and tests mint synthetic pairs. A stale generation is
// rejected by the timeline.
struct AnimationTarget {
    std::uint64_t token = 0;
    std::uint32_t generation = 0;

    constexpr bool is_valid() const noexcept { return token != 0; }

    friend constexpr bool operator==(const AnimationTarget& a,
                                     const AnimationTarget& b) noexcept {
        return a.token == b.token && a.generation == b.generation;
    }
    friend constexpr bool operator!=(const AnimationTarget& a,
                                     const AnimationTarget& b) noexcept {
        return !(a == b);
    }
};

// The animated property channels the timeline tracks. Values are in the
// units of the owning view (logical units, normalized opacity or a model
// value); the per-channel settling tolerances follow DESIGN.txt 11.2.
enum class AnimatedProperty {
    Value,
    Opacity,
    PositionX,
    PositionY,
    Width,
    Height,
    CornerRadius,
    BlurSigma,
};

// Presentation state of one animated channel.
struct AnimationState {
    double value = 0.0;
    double velocity = 0.0;
    bool animating = false;
};

// A completed channel, drained by the owner at the frame boundary after
// Timeline::advance settled it (at most once per channel).
struct AnimationCompletion {
    AnimationTarget target{};
    AnimatedProperty property = AnimatedProperty::Value;
};

// The animation timeline: presentation values of typed property channels
// evaluated at one monotonic time, with the model target authoritative on
// mutation. A compatible spring retarget carries the current value and
// velocity; a duration curve restarts from the current value. This type
// has no view, UI or runtime dependency; the runtime binds views to it in
// a later phase.
class Timeline {
public:
    FLUIDO_API Timeline();
    FLUIDO_API ~Timeline();
    FLUIDO_API Timeline(Timeline&&) noexcept;
    FLUIDO_API Timeline& operator=(Timeline&&) noexcept;
    Timeline(const Timeline&) = delete;
    Timeline& operator=(const Timeline&) = delete;

    // Registers a channel with its initial presentation value (velocity
    // zero). Re-registering an existing channel resets its presentation.
    FLUIDO_API void track(AnimationTarget target, AnimatedProperty property,
                          double initial_value);
    // Drops a channel (the target was destroyed/removed). Pending motion
    // ends without a completion record.
    FLUIDO_API void untrack(AnimationTarget target,
                            AnimatedProperty property);
    // Drops every channel of one target (the whole animated object was
    // destroyed or detached). Pending motion ends without completion
    // records; the owner of the tree cancels its scheduled animation at
    // the detach boundary.
    FLUIDO_API void untrack_target(AnimationTarget target);

    // Sets the model target of a channel with the animation to use.
    // Retargeting a running channel preserves the current presentation
    // value and velocity (spring) or restarts from the current value
    // (duration curve).
    FLUIDO_API void set_target(AnimationTarget target,
                               AnimatedProperty property,
                               double target_value,
                               const AnimationSpec& spec);

    // Evaluates every active channel at `now` (one monotonic time base
    // across the timeline; a non-advancing or negative delta is ignored).
    // Settled channels snap to their targets exactly and are recorded in
    // the completion list drained by take_completions().
    FLUIDO_API void advance(MonotonicTime now);

    // Current presentation state of a channel (untracked channels read as
    // settled zero).
    [[nodiscard]] FLUIDO_API AnimationState state(
        AnimationTarget target, AnimatedProperty property) const noexcept;
    [[nodiscard]] FLUIDO_API bool is_animating(
        AnimationTarget target, AnimatedProperty property) const noexcept;
    [[nodiscard]] FLUIDO_API bool has_active_channels() const noexcept;

    // Earliest time any channel needs evaluation at, for host scheduling:
    // the exact end of running duration channels and a conservative
    // envelope-decay estimate for springs. No channel active means no
    // deadline: the host stops waking.
    [[nodiscard]] FLUIDO_API std::optional<MonotonicTime> next_deadline()
        const noexcept;

    // Completions settled since the last drain, in settle order.
    [[nodiscard]] FLUIDO_API std::vector<AnimationCompletion>
    take_completions();

private:
    struct Impl;
    // Private channel table; the implementation lives in the animation
    // domain sources.
    std::unique_ptr<Impl> impl_;
};

// Reduced-motion resolution policy (DESIGN.txt 11.2): springs resolve to
// immediate placement; a duration spec survives only for opacity-style
// feedback, clamped to at most 0.1 s.
enum class MotionReduction {
    None,
    Reduced,
};

// Groups model changes with one default motion. Changes may carry an
// explicit spec that overrides the default for that property (the inner
// precedence of nested transactions). Committing coalesces repeated
// changes of the same channel to the final target, applies the
// reduced-motion resolution and leaves the carrying presentation state
// untouched on the timeline.
class AnimationTransaction {
public:
    AnimationTransaction() = default;

    FLUIDO_API void set_default_spec(const AnimationSpec& spec);

    FLUIDO_API void change(AnimationTarget target,
                            AnimatedProperty property,
                            double target_value);
    FLUIDO_API void change(AnimationTarget target,
                           AnimatedProperty property, double target_value,
                           const AnimationSpec& explicit_spec);

    [[nodiscard]] FLUIDO_API bool empty() const noexcept;
    FLUIDO_API void clear() noexcept;

    // Applies the recorded changes to the timeline. Channels not yet
    // tracked are registered from the timeline's current presentation of
    // them (zero when unknown).
    FLUIDO_API void commit(
        Timeline& timeline,
        MotionReduction reduction = MotionReduction::None) const;

private:
    struct Change {
        AnimationTarget target{};
        AnimatedProperty property = AnimatedProperty::Value;
        double target_value = 0.0;
        bool has_explicit_spec = false;
        AnimationSpec explicit_spec{};
    };

    AnimationSpec default_spec_{};
    bool has_default_spec_ = false;
    std::vector<Change> changes_;
};

} // namespace fluido
