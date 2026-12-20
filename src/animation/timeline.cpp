// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

#include "timeline.hpp"

namespace fluido {

namespace {

bool same_key(const Channel& channel, AnimationTarget target,
              AnimatedProperty property) noexcept {
    return channel.target == target && channel.property == property;
}

// Envelope decay rate of the active spring, used for the conservative
// deadline estimate. Underdamped/critical decay like e^{-z w t}; the
// overdamped tail decays like e^{-r2 t}.
double spring_decay_rate(const SpringTuning& tuning) noexcept {
    constexpr double kTau = 6.283185307179586476925287;
    constexpr double kCriticalEps = 0.001;
    const double response =
        tuning.response < 0.01 ? 0.01 : tuning.response;
    const double omega = kTau / response;
    if (tuning.damping > 1.0 + kCriticalEps) {
        const double root = std::sqrt(tuning.damping * tuning.damping - 1.0);
        return omega * (tuning.damping - root);
    }
    return std::max(tuning.damping, 0.1) * omega;
}

// Estimated seconds until a spring channel's remaining motion drops below
// its position tolerance, from the current envelope and the decay rate.
double spring_settle_estimate(const Channel& channel) noexcept {
    const SpringStep step = evaluate_spring(
        channel.value - channel.target_value, channel.velocity, 0.0,
        channel.spec.tuning(), 0.0);
    const double reach = step.reach;
    if (!std::isfinite(reach)) {
        return 1.0;
    }
    const ChannelTolerance tol = channel.tolerance();
    if (reach <= tol.position) {
        return 0.0;
    }
    const double rate = spring_decay_rate(channel.spec.tuning());
    if (!(rate > 1e-9)) {
        return 1.0;
    }
    // ln(reach / tolerance) / rate, floored at one frame period so the
    // estimate never requests a zero-length wake.
    return std::max(std::log(reach / tol.position) / rate, 1.0 / 240.0);
}

} // namespace

ChannelTolerance channel_tolerance(AnimatedProperty property) noexcept {
    switch (property) {
    case AnimatedProperty::Opacity:
        return ChannelTolerance{0.002, 0.004};
    case AnimatedProperty::Value:
    case AnimatedProperty::PositionX:
    case AnimatedProperty::PositionY:
    case AnimatedProperty::Width:
    case AnimatedProperty::Height:
    case AnimatedProperty::CornerRadius:
    case AnimatedProperty::BlurSigma:
        break;
    }
    return ChannelTolerance{0.1, 0.2};
}

Channel* ChannelTable::find(AnimationTarget target,
                            AnimatedProperty property) noexcept {
    for (Channel& channel : channels_) {
        if (same_key(channel, target, property)) {
            return &channel;
        }
    }
    return nullptr;
}

const Channel* ChannelTable::find(AnimationTarget target,
                                   AnimatedProperty property) const noexcept {
    for (const Channel& channel : channels_) {
        if (same_key(channel, target, property)) {
            return &channel;
        }
    }
    return nullptr;
}

Channel& ChannelTable::ensure(AnimationTarget target,
                              AnimatedProperty property) {
    if (Channel* channel = find(target, property)) {
        return *channel;
    }
    Channel& channel = channels_.emplace_back();
    channel.target = target;
    channel.property = property;
    return channel;
}

bool ChannelTable::erase(AnimationTarget target,
                          AnimatedProperty property) noexcept {
    const auto it = std::find_if(channels_.begin(), channels_.end(),
                                 [&](const Channel& channel) {
                                     return same_key(channel, target, property);
                                 });
    if (it == channels_.end()) {
        return false;
    }
    channels_.erase(it);
    return true;
}

std::size_t ChannelTable::erase_target(AnimationTarget target) noexcept {
    const auto kept = std::stable_partition(
        channels_.begin(), channels_.end(),
        [&](const Channel& channel) {
            return channel.target != target;
        });
    const std::size_t dropped =
        static_cast<std::size_t>(channels_.end() - kept);
    channels_.erase(kept, channels_.end());
    return dropped;
}

struct Timeline::Impl {
    ChannelTable table;
    std::vector<AnimationCompletion> completions;
};

Timeline::Timeline() : impl_(std::make_unique<Impl>()) {}
Timeline::~Timeline() = default;
Timeline::Timeline(Timeline&&) noexcept = default;
Timeline& Timeline::operator=(Timeline&&) noexcept = default;

void Timeline::track(AnimationTarget target, AnimatedProperty property,
                     double initial_value) {
    if (!target.is_valid()) {
        return;
    }
    Channel& channel = impl_->table.ensure(target, property);
    channel.value = initial_value;
    channel.velocity = 0.0;
    channel.target_value = initial_value;
    channel.spec = AnimationSpec::immediate().value();
    channel.elapsed_seconds = 0.0;
    channel.start_value = initial_value;
    channel.has_time = false;
    channel.active = false;
}

void Timeline::untrack(AnimationTarget target, AnimatedProperty property) {
    impl_->table.erase(target, property);
}

void Timeline::untrack_target(AnimationTarget target) {
    if (!target.is_valid()) {
        return;
    }
    (void)impl_->table.erase_target(target);
}

void Timeline::set_target(AnimationTarget target, AnimatedProperty property,
                           double target_value, const AnimationSpec& spec) {
    if (!target.is_valid()) {
        return;
    }
    Channel& channel = impl_->table.ensure(target, property);
    channel.target_value = target_value;
    switch (spec.kind()) {
    case AnimationSpec::Kind::Immediate:
        channel.value = target_value;
        channel.velocity = 0.0;
        channel.active = false;
        impl_->completions.push_back(
            AnimationCompletion{target, property});
        return;
    case AnimationSpec::Kind::Spring:
        // Retarget preserves the current presentation value and velocity.
        channel.spec = spec;
        channel.active = true;
        channel.elapsed_seconds = 0.0;
        channel.start_value = channel.value;
        return;
    case AnimationSpec::Kind::Duration:
        // A duration curve restarts from the current presentation value.
        channel.spec = spec;
        channel.active = true;
        channel.elapsed_seconds = 0.0;
        channel.start_value = channel.value;
        channel.velocity = 0.0;
        return;
    }
}

void Timeline::advance(MonotonicTime now) {
    for (Channel& channel : impl_->table.channels()) {
        if (!channel.active) {
            channel.last_time = now;
            channel.has_time = true;
            continue;
        }
        if (!channel.has_time) {
            // First evaluation of a freshly targeted channel: establish the
            // time base without stepping (a zero-length first step).
            channel.last_time = now;
            channel.has_time = true;
            continue;
        }
        const double dt = (now - channel.last_time).to_seconds();
        if (!(dt > 0.0)) {
            continue;
        }
        channel.last_time = now;

        if (channel.spec.kind() == AnimationSpec::Kind::Duration) {
            channel.elapsed_seconds += dt;
            const double duration = channel.spec.duration_seconds();
            if (channel.elapsed_seconds >= duration) {
                channel.value = channel.target_value;
                channel.velocity = 0.0;
                channel.active = false;
                impl_->completions.push_back(
                    AnimationCompletion{channel.target, channel.property});
                continue;
            }
            const double progress =
                channel.elapsed_seconds / duration;
            channel.value = channel.start_value +
                             (channel.target_value - channel.start_value) *
                                 channel.spec.curve().evaluate(progress);
            continue;
        }

        // Spring channel: the closed-form step toward the model target.
        const SpringStep stepped = evaluate_spring(
            channel.value, channel.velocity, channel.target_value,
            channel.spec.tuning(), dt);
        if (!std::isfinite(stepped.value) ||
            !std::isfinite(stepped.velocity)) {
            // A degenerate step leaves the presentation untouched.
            continue;
        }
        channel.value = channel.target_value + stepped.value;
        channel.velocity = stepped.velocity;
        const ChannelTolerance tol = channel.tolerance();
        if (stepped.reach < tol.position &&
            std::fabs(channel.velocity) < tol.velocity) {
            channel.value = channel.target_value;
            channel.velocity = 0.0;
            channel.active = false;
            impl_->completions.push_back(
                AnimationCompletion{channel.target, channel.property});
        }
    }
}

AnimationState Timeline::state(AnimationTarget target,
                               AnimatedProperty property) const noexcept {
    const Channel* channel = impl_->table.find(target, property);
    if (channel == nullptr) {
        return AnimationState{};
    }
    return AnimationState{channel->value, channel->velocity, channel->active};
}

bool Timeline::is_animating(AnimationTarget target,
                            AnimatedProperty property) const noexcept {
    const Channel* channel = impl_->table.find(target, property);
    return channel != nullptr && channel->active;
}

bool Timeline::has_active_channels() const noexcept {
    for (const Channel& channel : impl_->table.channels()) {
        if (channel.active) {
            return true;
        }
    }
    return false;
}

std::optional<MonotonicTime> Timeline::next_deadline() const noexcept {
    std::optional<MonotonicTime> deadline;
    for (const Channel& channel : impl_->table.channels()) {
        if (!channel.active) {
            continue;
        }
        std::optional<MonotonicTime> candidate;
        if (channel.spec.kind() == AnimationSpec::Kind::Duration) {
            const double remaining =
                channel.spec.duration_seconds() - channel.elapsed_seconds;
            candidate = channel.last_time +
                        Duration::from_seconds(std::max(remaining, 0.0));
        } else {
            candidate = channel.last_time +
                        Duration::from_seconds(spring_settle_estimate(channel));
        }
        if (!deadline.has_value() || candidate < deadline) {
            deadline = candidate;
        }
    }
    return deadline;
}

std::vector<AnimationCompletion> Timeline::take_completions() {
    return std::move(impl_->completions);
}

} // namespace fluido
