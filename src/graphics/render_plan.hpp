// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private graphics domain header: the resolved render plan of one frame.
// The plan walks the display list once, applies the accumulated transform,
// opacity and clip scopes, and produces ordered entries with target-space
// bounds; the backend encodes GPU passes from it.

#include <cstdint>
#include <vector>

#include "damage_region.hpp"
#include "display_list.hpp"

#include <fluido/graphics/render_frame.hpp>

namespace fluido {

struct PlanDraw {
    DisplayList::Draw draw;   // payload copy
    Transform transform{};    // accumulated local-to-target
    float opacity = 1.0F;    // accumulated alpha
    Rect clip{};             // effective clip in target float coordinates,
                             // or the full extent rect when no clip is open
    Rect bounds{};           // target-space raster bounds: the transformed
                             // draw bounds clipped to the clip
};

struct PlanEntry {
    enum class Kind {
        Draw,
        GroupBegin,
        GroupEnd,
    };
    Kind kind = Kind::Draw;
    PlanDraw draw{};         // Kind::Draw
    float group_opacity = 1.0F; // Kind::GroupBegin
    Rect group_bounds{};     // resolved extent of the group
};

struct RenderPlan {
    std::vector<PlanEntry> entries;
    DamageRegion damage;      // filled by the renderer from the scene diff
    bool full_damage = true;
    std::uint32_t draw_count = 0;
};

// Builds the plan of a frame. Rejects clips pushed under a non-axis-aligned
// accumulated transform (the painter already rejects them at record time;
// this is the owning re-check), and returns the ordered entries with
// resolved state.
[[nodiscard]] Result<RenderPlan> build_render_plan(const RenderFrame& frame);

} // namespace fluido
