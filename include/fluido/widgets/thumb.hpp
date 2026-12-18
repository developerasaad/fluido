// Port of widgets/thumb.rs: the thumb of sliders, switches, segmented
// controls and the tab bar. An opaque knob that lifts into a clear lens and
// changes shape with acceleration.

#pragma once

#include <fluido/animation.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/material.hpp>

namespace fluido {

/// The shape and state of a thumb in one frame.
struct ThumbFrame {
    Vec2 size;
    /// Size without the stretch.
    Vec2 base;
    float lift = 0.0f;
    float bend = 0.0f;
    /// Not moving and not lifted.
    bool at_rest = false;
};

/// How a droplet gives way to acceleration.
struct ThumbFlex {
    /// Smooths the acceleration.
    Tuning chase;
    /// Change of the height at the limit.
    float amount = 0.0f;
    /// Acceleration that reaches three quarters of the limit, in 1000
    /// points per second squared.
    float at = 0.0f;
    /// Part of the change the width takes on. 1 keeps the area.
    float width = 1.0f;
    /// How the lens sinks back into the knob once it is home.
    Tuning settle;

    /// Thumbs, fitted to the reference footage.
    static const ThumbFlex THUMB;
    /// The blob of a tab bar, fitted to the iOS 27 clips: it stretches wide
    /// as it lands and settles without a wobble.
    static const ThumbFlex BLOB;

    /// Returns the flex for a material of `liquidity`. 0.5 keeps it as it
    /// is, 0 makes it rigid, 1 stretches more and wobbles longer.
    ThumbFlex liquid(float liquidity) const;
};

/// State of a thumb. Positions are relative to the control, so moving the
/// control (dragging its window, scrolling) does not move the thumb inside
/// it.
struct Thumb {
    /// Center along the axis of travel, from the left edge of the control.
    Spring pos;
    Spring lift;
    /// Follows the velocity; its own rate of change is the smoothed
    /// acceleration that shapes the drop.
    Spring chase;

    /// `raised` keeps the droplet lifted. `rest` and `lifted` are its sizes.
    ThumbFrame step(
        Context& ctx,
        float target,
        const Tuning& follow,
        bool raised,
        const Vec2& rest,
        const Vec2& lifted);
    ThumbFrame step_flex(
        Context& ctx,
        float target,
        const Tuning& follow,
        bool raised,
        const Vec2& rest,
        const Vec2& lifted,
        const ThumbFlex& flex);
};

/// Where the thumb is being dragged, shared by the three controls.
/// Positions are relative to `ox`.
std::optional<float> drag_target(
    Context& ctx,
    const Id& id,
    const Response& r,
    float ox,
    float pos,
    float lo,
    float hi,
    float limit);

/// Where the thumb is drawn.
Rect thumb_rect(const Context& ctx, const Vec2& center, const ThumbFrame& f);

/// Glass of a droplet: solid knob at rest, clear lens when lifted. `k` is
/// the scale of the control.
Glass thumb_glass(const Context& ctx, const Rect& rect, const ThumbFrame& f, Color knob, float k);

Thumb load_thumb(Context& ctx, const Id& id);
void store_thumb(Context& ctx, const Id& id, const Thumb& d);

}  // namespace fluido
