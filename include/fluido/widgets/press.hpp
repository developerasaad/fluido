// Port of widgets/press.rs: press response shared by buttons and other
// controls. The surface swells and stretches towards the pointer.

#pragma once

#include <fluido/animation.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/material.hpp>

namespace fluido {

/// Returns how far an elastic edge gives when pulled by `distance`. The
/// result approaches `limit` but never reaches it.
float rubber_band(float distance, float limit);

/// The press response of a control in this frame: the surface swells and
/// stretches towards the pointer. Use it for your own controls.
class PressEffect {
  public:
    struct State {
        Spring press;
        Spring2d pull;
        Spring hover;
        Spring glow;
        /// Where the pointer went down, from the center of the control.
        Vec2 glow_at;
    };

    /// Where to draw the surface. It equals the widget rectangle at rest.
    Rect rect;
    /// Scale for the content, so it grows with the surface.
    float scale = 1.0f;
    /// How far the press has gone, from 0 to about 1.
    float amount = 0.0f;
    /// For fills and menu rows. Glass itself does not react to hover.
    float hover = 0.0f;
    /// Rotation for the highlights while pulled sideways, in radians.
    float bend = 0.0f;
    /// Light where the pointer pressed: position and strength from 0 to 1.
    /// It rises at once and fades after the release.
    std::optional<std::pair<Vec2, float>> glow;

    /// Updates the press state of the widget behind `response`. `strength`
    /// scales the effect, 0 turns it off.
    static PressEffect update(Context& ctx, const Response& r, float strength);

    /// Applies the effect to the glass of the widget.
    void apply(Glass& glass) const;
};

}  // namespace fluido
