// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <algorithm>

#include "timeline.hpp"

namespace fluido {

namespace {

// Reduced-motion resolution (DESIGN.txt 11.2): springs and geometric
// duration movements resolve to immediate placement; opacity-style
// feedback survives clamped to at most 0.1 s on the shared ease-out.
AnimationSpec resolve_reduced(const AnimationSpec& spec,
                              AnimatedProperty property) {
    if (spec.kind() == AnimationSpec::Kind::Duration &&
        property == AnimatedProperty::Opacity &&
        spec.duration_seconds() > 0.0) {
        const double seconds =
            std::min(spec.duration_seconds(), 0.10);
        const Result<AnimationSpec> kept =
            AnimationSpec::duration(DurationCurve::ease_out(), seconds);
        if (kept.has_value()) {
            return kept.value();
        }
    }
    return AnimationSpec::immediate().value();
}

} // namespace

void AnimationTransaction::set_default_spec(const AnimationSpec& spec) {
    default_spec_ = spec;
    has_default_spec_ = true;
}

void AnimationTransaction::change(AnimationTarget target,
                                  AnimatedProperty property,
                                  double target_value) {
    Change change;
    change.target = target;
    change.property = property;
    change.target_value = target_value;
    changes_.push_back(change);
}

void AnimationTransaction::change(AnimationTarget target,
                                   AnimatedProperty property,
                                   double target_value,
                                   const AnimationSpec& explicit_spec) {
    Change change;
    change.target = target;
    change.property = property;
    change.target_value = target_value;
    change.has_explicit_spec = true;
    change.explicit_spec = explicit_spec;
    changes_.push_back(change);
}

bool AnimationTransaction::empty() const noexcept {
    return changes_.empty();
}

void AnimationTransaction::clear() noexcept {
    changes_.clear();
}

void AnimationTransaction::commit(Timeline& timeline,
                                  MotionReduction reduction) const {
    // Coalesce repeated changes of one channel to the final target and
    // spec: the last explicit spec, else the default.
    std::vector<AnimationTransaction::Change> coalesced;
    for (const Change& change : changes_) {
        const auto it =
            std::find_if(coalesced.begin(), coalesced.end(),
                         [&](const Change& other) {
                             return other.target == change.target &&
                                    other.property == change.property;
                         });
        if (it != coalesced.end()) {
            *it = change;
        } else {
            coalesced.push_back(change);
        }
    }
    for (const Change& change : coalesced) {
        AnimationSpec spec;
        if (change.has_explicit_spec) {
            spec = change.explicit_spec;
        } else if (has_default_spec_) {
            spec = default_spec_;
        } else {
            // A transaction without any spec falls back to the standard
            // preset so grouped model changes still produce defined motion.
            spec = motion::standard();
        }
        if (reduction == MotionReduction::Reduced) {
            spec = resolve_reduced(spec, change.property);
        }
        timeline.set_target(change.target, change.property,
                            change.target_value, spec);
    }
}

} // namespace fluido
