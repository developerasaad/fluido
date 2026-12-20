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
    Rect coverage_bounds{};  // unclipped transformed bounds including the
                             // material effect reach (material route only)
    int material_group = -1; // index into RenderPlan::material_groups;
                             // -1 for ungrouped draws
};

// One explicit material group: its member draws (Shape-form draws with
// frost/glass or shadowed solid material descriptions recorded inside the
// group scope) merge through a bounded SDF union in one material pass.
// The merged pass executes at the first member's position in the entry
// order; non-member draws recorded between members render above the whole
// merged surface (a group is one logical functional cluster, DESIGN.txt
// 7.5).
struct MaterialGroupPlan {
    MaterialGroupId id{};
    float merge_distance = 0.0F;
    std::vector<std::size_t> members; // entry indices of member draws
    Rect bounds{};                    // union of member coverage bounds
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
    std::vector<MaterialGroupPlan> material_groups;
    DamageRegion damage;      // filled by the renderer from the scene diff
    bool full_damage = true;
    std::uint32_t draw_count = 0;
    // Glyph parameter records the text draws will append (sizes the
    // renderer's draw parameter buffer with draw_count).
    std::uint32_t text_glyph_count = 0;
    // Draws routed through the material pass (grouped or standalone):
    // sizes the renderer's material record buffers before encoding.
    std::uint32_t material_draw_count = 0;
};

// Builds the plan of a frame. Rejects clips pushed under a non-axis-aligned
// accumulated transform (the painter already rejects them at record time;
// this is the owning re-check), and returns the ordered entries with
// resolved state.
[[nodiscard]] FLUIDO_API Result<RenderPlan> build_render_plan(
    const RenderFrame& frame);

} // namespace fluido
