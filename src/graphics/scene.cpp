// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "scene.hpp"

#include <algorithm>

namespace fluido {

namespace {

// Transforms a local rect to the conservative target-space bounds of its
// four mapped corners. An empty rect stays empty.
Rect transform_bounds(const Rect& rect, const Transform& transform) {
    if (rect.is_empty()) {
        return Rect{};
    }
    const Point corners[4] = {
        transform.map(Point{rect.left(), rect.top()}),
        transform.map(Point{rect.right(), rect.top()}),
        transform.map(Point{rect.right(), rect.bottom()}),
        transform.map(Point{rect.left(), rect.bottom()}),
    };
    float x0 = corners[0].x;
    float y0 = corners[0].y;
    float x1 = corners[0].x;
    float y1 = corners[0].y;
    for (const Point& corner : corners) {
        x0 = std::min(x0, corner.x);
        y0 = std::min(y0, corner.y);
        x1 = std::max(x1, corner.x);
        y1 = std::max(y1, corner.y);
    }
    return Rect{Point{x0, y0}, Size{x1 - x0, y1 - y0}};
}

struct ScopeAccumulator {
    std::size_t push_index = 0;
    Rect extent{};
};

} // namespace

std::vector<Rect> command_footprints(const DisplayList& list,
                                     const Scale& scale) {
    const std::size_t count = list.commands().size();
    std::vector<Rect> footprints(count, Rect{});
    // Footprints live in target pixels: the scale maps the recorded
    // logical geometry before the scope transforms compose on it.
    Transform accumulated =
        Transform::scaling(scale.value, scale.value);
    std::vector<Transform> transform_stack;
    std::vector<Rect> clip_stack; // target-space; empty = unbounded
    std::vector<ScopeAccumulator> scopes;
    for (std::size_t i = 0; i < count; ++i) {
        const DisplayList::Command& command = list.commands()[i];
        switch (command.kind) {
        case DisplayList::Kind::PushClip:
        case DisplayList::Kind::PushTransform:
        case DisplayList::Kind::PushOpacity:
        case DisplayList::Kind::BeginGroup:
        case DisplayList::Kind::PushMaterialGroup: {
            ScopeAccumulator scope;
            scope.push_index = i;
            if (command.kind == DisplayList::Kind::PushClip) {
                // The clip rectangle itself is part of the scope extent:
                // widening or moving the clip reveals and hides pixels
                // there even where no draw covers it.
                const Rect clip = transform_bounds(command.clip, accumulated);
                scope.extent = clip;
                clip_stack.push_back(clip);
            }
            scopes.push_back(scope);
            if (command.kind == DisplayList::Kind::PushTransform) {
                transform_stack.push_back(accumulated);
                accumulated = accumulated * command.transform;
            }
            break;
        }
        case DisplayList::Kind::PopClip:
        case DisplayList::Kind::PopTransform:
        case DisplayList::Kind::PopOpacity:
        case DisplayList::Kind::EndGroup:
        case DisplayList::Kind::PopMaterialGroup: {
            // Scopes nest properly (the painter's LIFO stack), so the pop
            // closes the innermost open scope.
            if (!scopes.empty()) {
                const ScopeAccumulator scope = scopes.back();
                scopes.pop_back();
                footprints[scope.push_index] = scope.extent;
            }
            if (command.kind == DisplayList::Kind::PopClip &&
                !clip_stack.empty()) {
                clip_stack.pop_back();
            }
            if (command.kind == DisplayList::Kind::PopTransform &&
                !transform_stack.empty()) {
                accumulated = transform_stack.back();
                transform_stack.pop_back();
            }
            break;
        }
        case DisplayList::Kind::Draw: {
            Rect bounds = transform_bounds(list.command_bounds(command),
                                            accumulated);
            for (const Rect& clip : clip_stack) {
                bounds = bounds.intersection(clip);
            }
            footprints[i] = bounds;
            for (ScopeAccumulator& scope : scopes) {
                scope.extent = scope.extent.unite(bounds);
            }
            break;
        }
        }
    }
    return footprints;
}

DamageRegion compute_scene_damage(const SurfaceSceneState& state,
                                  const RenderFrame& frame) {
    const PixelSize extent = frame.pixel_size();
    DamageRegion damage;
    // A scale change rewrites the logical-to-buffer mapping of the whole
    // scene even when the pixel extent stays the same.
    if (!state.has_last || frame.full_damage() ||
        state.extent != extent || !(state.last_scale == frame.scale())) {
        damage.mark_full();
        return damage;
    }
    const std::vector<Rect> old_footprints =
        command_footprints(state.last_list, frame.scale());
    const std::vector<Rect> new_footprints =
        command_footprints(frame.display_list(), frame.scale());
    const std::size_t old_count = old_footprints.size();
    const std::size_t new_count = new_footprints.size();
    const std::size_t common = std::max(old_count, new_count);
    for (std::size_t i = 0; i < common; ++i) {
        const bool equal_commands =
            i < old_count && i < new_count &&
            state.last_list.commands()[i] == frame.display_list().commands()[i];
        if (equal_commands) {
            continue;
        }
        if (i < old_count) {
            damage.add_rect(old_footprints[i]);
        }
        if (i < new_count) {
            damage.add_rect(new_footprints[i]);
        }
    }
    return damage;
}

} // namespace fluido
