// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private graphics domain header: the per-surface scene state (the last
// successfully rendered display list and extent) and the damage diff of an
// incoming frame against it. The renderer owns one scene state per surface
// identity; a failed render never advances it.

#include "damage_region.hpp"
#include "display_list.hpp"

#include <fluido/graphics/render_frame.hpp>

// Export control for the designated test seam (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

struct SurfaceSceneState {
    DisplayList last_list;
    PixelSize extent{};
    Scale last_scale{};
    bool has_last = false;
};

// Target-space footprint of every command of a display list: for a draw,
// its transformed bounds; for a scope push, the extent of the whole scope
// (the union of the draws inside it, plus the clip rectangle itself), so a
// changed opacity, transform or clip value damages the pixels it governs.
// Pops carry no footprint of their own.
[[nodiscard]] std::vector<Rect> command_footprints(const DisplayList& list,
                                                 const Scale& scale);

// Effective damage of a frame against a surface scene state: the declared
// full-damage flag, a first frame, an extent change or an unprovable
// structural mismatch degrade to the full-target region; otherwise the
// union of the footprints of every index-wise unequal command of the two
// lists. Equal commands render identically wherever the accumulated scope
// state is equal, and the damaged region is rebuilt from every command
// intersecting it, so equal commands outside the damage stay valid.
[[nodiscard]] FLUIDO_API DamageRegion compute_scene_damage(
    const SurfaceSceneState& state, const RenderFrame& frame);

} // namespace fluido
