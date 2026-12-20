// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private ui domain header: the frame scene builder. Walks the attached
// tree in paint order, applies the per-view presentation (transform,
// opacity, animated channels of the surface timeline) and records the
// display list through the public Painter; the runtime consumes the
// immutable RenderFrame.

#include <fluido/animation/animation.hpp>
#include <fluido/graphics/render_frame.hpp>

#include "tree.hpp"

namespace fluido {

class ViewSceneBuilder {
public:
    struct Inputs {
        ViewTree& tree;
        const AppearanceSnapshot& appearance;
        TextSystem* text = nullptr;
        float scale = 1.0F;
        std::uint64_t scene_generation = 1;
        MonotonicTime timestamp{};
        Size logical_size{};
        PixelSize pixel_size{};
        bool full_damage = true;
    };

    // Records the tree into one immutable frame payload.
    [[nodiscard]] static Result<RenderFrame> build(const Inputs& inputs);

private:
    static void paint_view(Painter& painter, View& view,
                           const PaintContext& context,
                           const ViewTree& tree);
};

} // namespace fluido
