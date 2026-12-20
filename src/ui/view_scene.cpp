// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "view_scene.hpp"

#include <utility>

#include <fluido/graphics/painter.hpp>
#include <fluido/ui/container.hpp>

namespace fluido {

namespace {

// Presentation opacity of a view: the timeline channel while animating,
// the model value otherwise.
float effective_opacity(const View& view, Timeline* timeline) {
    if (timeline == nullptr) {
        return view.opacity();
    }
    const AnimationTarget target = view.id().is_valid()
                                      ? AnimationTarget{
                                            static_cast<std::uint64_t>(
                                                view.id().slot()),
                                            view.id().generation()}
                                      : AnimationTarget{};
    if (timeline->is_animating(target, AnimatedProperty::Opacity)) {
        return static_cast<float>(
            timeline->state(target, AnimatedProperty::Opacity).value);
    }
    return view.opacity();
}

// Local transform of a view inside its parent's space, with the animated
// position channels replacing the translation while they run.
Transform effective_local_transform(const View& view, Timeline* timeline) {
    Transform transform = view.transform();
    if (timeline == nullptr || !view.id().is_valid()) {
        return transform;
    }
    const AnimationTarget target{static_cast<std::uint64_t>(view.id().slot()),
                                 view.id().generation()};
    const bool animating_x =
        timeline->is_animating(target, AnimatedProperty::PositionX);
    const bool animating_y =
        timeline->is_animating(target, AnimatedProperty::PositionY);
    if (animating_x || animating_y) {
        return Transform::from_rows(
            transform.m11(), transform.m12(), transform.m21(),
            transform.m22(),
            animating_x
                ? float(timeline->state(target, AnimatedProperty::PositionX)
                             .value)
                : transform.dx(),
            animating_y
                ? float(timeline->state(target, AnimatedProperty::PositionY)
                             .value)
                : transform.dy());
    }
    return transform;
}

} // namespace

Result<RenderFrame> ViewSceneBuilder::build(const Inputs& inputs) {
    View* root = inputs.tree.root();
    if (root == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "ViewSceneBuilder::build: the surface has no view root"));
    }
    if (!root->is_effectively_visible()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "ViewSceneBuilder::build: the root view is not visible"));
    }

    Painter painter;
    inputs.tree.begin_deferral();
    const Rect local{Point{}, inputs.logical_size};
    paint_view(painter, *root,
              PaintContext(inputs.appearance, local, inputs.scale,
                           inputs.text),
              inputs.tree.timeline());
    inputs.tree.end_deferral();

    RenderFrameInfo info;
    info.surface = inputs.tree.surface();
    info.scene_generation = inputs.scene_generation;
    info.timestamp = inputs.timestamp;
    info.logical_size = inputs.logical_size;
    info.pixel_size = inputs.pixel_size;
    info.scale = Scale{inputs.scale};
    info.full_damage = inputs.full_damage;
    info.text_system = inputs.text;
    return painter.finish(info);
}

void ViewSceneBuilder::paint_view(Painter& painter, View& view,
                                  const PaintContext& context,
                                  Timeline* timeline) {
    const Transform placement =
          Transform::translation(view.bounds().origin.x,
                                 view.bounds().origin.y) *
          effective_local_transform(view, timeline);

    // The walker pushes each view's placement; the view paints in its own
    // local space (origin at its top-left).
    Painter::Scope transform_scope = painter.transform(placement);
    const float opacity = effective_opacity(view, timeline);
    Painter::Scope opacity_scope = (opacity < 1.0F)
                                         ? painter.opacity(opacity)
                                         : Painter::Scope{};

    const Rect local_bounds{Point{}, view.bounds().size};
    view.paint(painter, PaintContext(context.appearance(), local_bounds,
                                    context.scale(), context.text_system()));

    if (Container* container = dynamic_cast<Container*>(&view)) {
        for (const std::unique_ptr<View>& child :
             container->children()) {
            if (child == nullptr ||
                child->visibility() != Visibility::Visible) {
                continue; // hidden and reserved subtrees do not paint
            }
            if (!child->is_effectively_visible()) {
                continue;
            }
            paint_view(painter, *child, context, timeline);
        }
    }
}

} // namespace fluido
