// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "display_list.hpp"

#include <cmath>

namespace fluido {

void DisplayList::reserve_more(std::size_t count) {
    commands_.reserve(commands_.size() + count);
}

void DisplayList::push(const Command& command) {
    commands_.push_back(command);
}

// A scope pop is only recorded when the open stack top actually is the
// matching push; the painter guarantees the pairing through its depth
// counters, and the check keeps the list structurally balanced.
bool DisplayList::pop_if_push_matches(Kind push_kind) {
    if (commands_.empty()) {
        return false;
    }
    const Kind top = commands_.back().kind;
    if ((push_kind == Kind::PushClip && top == Kind::PushClip) ||
        (push_kind == Kind::PushTransform && top == Kind::PushTransform) ||
        (push_kind == Kind::PushOpacity && top == Kind::PushOpacity)) {
        commands_.pop_back();
        return true;
    }
    return false;
}

// Every push of a given kind popped; groups begin/end paired. The painter
// records pushes and pops as separate commands, so balance means counts.
bool DisplayList::is_balanced() const noexcept {
    int clip = 0;
    int transform = 0;
    int opacity = 0;
    int groups = 0;
    int material_groups = 0;
    for (const Command& command : commands_) {
        switch (command.kind) {
        case Kind::PushClip: ++clip; break;
        case Kind::PopClip: --clip; break;
        case Kind::PushTransform: ++transform; break;
        case Kind::PopTransform: --transform; break;
        case Kind::PushOpacity: ++opacity; break;
        case Kind::PopOpacity: --opacity; break;
        case Kind::BeginGroup: ++groups; break;
        case Kind::EndGroup: --groups; break;
        case Kind::PushMaterialGroup: ++material_groups; break;
        case Kind::PopMaterialGroup: --material_groups; break;
        case Kind::Draw: break;
        }
        if (clip < 0 || transform < 0 || opacity < 0 || groups < 0 ||
            material_groups < 0) {
            return false;
        }
    }
    return clip == 0 && transform == 0 && opacity == 0 && groups == 0 &&
           material_groups == 0;
}

namespace {

Rect pad_bounds(const Rect& bounds, float pad) {
    if (bounds.is_empty()) {
        return bounds;
    }
    return Rect{Point{bounds.origin.x - pad, bounds.origin.y - pad},
                Size{bounds.size.width + 2.0F * pad,
                     bounds.size.height + 2.0F * pad}};
}

} // namespace

Rect DisplayList::command_bounds(const Command& command) const {
    if (command.kind != Kind::Draw) {
        return Rect{};
    }
    const Draw& draw = command.draw;
    switch (draw.form) {
    case Draw::Form::Shape:
        // Frost/glass (and shadowed solids) read the backdrop beyond the
        // shape: the command footprint carries the material's own effect
        // reach so damage and capture regions stay conservative.
        return pad_bounds(draw.shape.bounds, draw.material.effect_reach());
    case Draw::Form::PathFill:
        return draw.path.bounds();
    case Draw::Form::PathStroke: {
        // The outline reaches half the width beyond the path on every side;
        // round caps and joins cannot exceed the same half-width pad.
        return pad_bounds(draw.path.bounds(),
                          draw.stroke.width * 0.5F);
    }
    case Draw::Form::Image:
        return draw.destination;
    case Draw::Form::Text: {
        const TextLayoutMetrics& metrics = draw.layout.metrics();
        return Rect{draw.position,
                    Size{metrics.width, metrics.height}};
    }
    }
    return Rect{};
}

} // namespace fluido
