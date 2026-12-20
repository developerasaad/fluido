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
// the model value otherwise. The channel is keyed by the tree's checked
// target identity, the same mapping the transaction recording uses.
float effective_opacity(const View& view, const ViewTree& tree) {
    const Timeline* timeline = tree.timeline();
    if (timeline == nullptr) {
        return view.opacity();
    }
    const AnimationTarget target = tree.target_of(view);
    if (timeline->is_animating(target, AnimatedProperty::Opacity)) {
        return static_cast<float>(
            timeline->state(target, AnimatedProperty::Opacity).value);
    }
    return view.opacity();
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
              inputs.tree);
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
                                  const ViewTree& tree) {
    // The placement of the committed presentation: the arranged origin
    // composed with the animated local transform (the same geometry
    // the input router hit-tests against).
    const Transform placement = tree.presentation_placement(view);

    // The walker pushes each view's placement; the view paints in its own
    // local space (origin at its top-left).
    Painter::Scope transform_scope = painter.transform(placement);
    const float opacity = effective_opacity(view, tree);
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
            paint_view(painter, *child, context, tree);
        }
    }
}

} // namespace fluido
