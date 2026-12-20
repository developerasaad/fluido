// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private animation domain header: the channel table behind Timeline.
// A channel holds the presentation (value/velocity), the authoritative
// model target and the active specification of one animated property of
// one checked target.

#include <vector>

#include <fluido/animation/animation.hpp>

namespace fluido {

// Settling tolerances per property class (DESIGN.txt 11.2): position-like
// channels stop within 0.1 LU with 0.2 LU/s remaining velocity; opacity-like
// channels within 0.002 and 0.004 per second.
struct ChannelTolerance {
    double position = 0.1;
    double velocity = 0.2;
};

ChannelTolerance channel_tolerance(AnimatedProperty property) noexcept;

struct Channel {
    AnimationTarget target{};
    AnimatedProperty property = AnimatedProperty::Value;

    double value = 0.0;       // presentation value
    double velocity = 0.0;   // presentation velocity (spring channels)
    double target_value = 0.0; // model target
    AnimationSpec spec{};

    // Duration-channel progress state.
    double elapsed_seconds = 0.0;
    double start_value = 0.0; // presentation value when the duration began

    MonotonicTime last_time{};
    bool has_time = false;
    bool active = false;

    [[nodiscard]] ChannelTolerance tolerance() const noexcept {
        return channel_tolerance(property);
    }
};

// The channel table, keyed by (target token, generation, property). The
// count is bounded by the animated objects of a surface; linear lookup
// keeps the table small and deterministic.
class ChannelTable {
public:
    Channel* find(AnimationTarget target, AnimatedProperty property) noexcept;
    const Channel* find(AnimationTarget target,
                        AnimatedProperty property) const noexcept;
    Channel& ensure(AnimationTarget target, AnimatedProperty property);
    bool erase(AnimationTarget target, AnimatedProperty property) noexcept;
    // Erases every channel of one target (its owner was destroyed or
    // detached); returns the number of channels dropped.
    std::size_t erase_target(AnimationTarget target) noexcept;

    std::vector<Channel>& channels() noexcept { return channels_; }
    const std::vector<Channel>& channels() const noexcept {
        return channels_;
    }

private:
    std::vector<Channel> channels_;
};

} // namespace fluido
