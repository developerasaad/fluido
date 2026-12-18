// Port of widgets/popup.rs: popups and tooltips. A popup grows out of the
// control that opened it.

#pragma once

#include <fluido/animation.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/input.hpp>
#include <fluido/material.hpp>
#include <fluido/paint.hpp>
#include <fluido/ui.hpp>

#include <functional>

namespace fluido {

/// How far a popup has formed, 0 to 1. The anchor fades out with it.
float popup_progress(Context& ctx, const Id& id);

/// Glass bubble that grows out of `anchor` while `Context::popup_open` is
/// set for `id`, and flows back when it closes.
void popup(
    Context& ctx,
    const Id& id,
    const Rect& anchor,
    float width,
    const std::function<void(Ui&)>& f);

/// Blur radius of the content of an overlay that has just started to form.
inline constexpr float BLUR_WHILE_FORMING = 10.0f;

/// How present the glass of a popup is at progress `t`. A menu button fades
/// its own glass with `1 - popup_presence(t)`.
inline float popup_presence(float t) {
    return smoothstep(0.0f, 0.4f, t);
}

/// Blurs what is under `rect` by `radius`, mixed in at `presence`, so the
/// blur of an overlay fades out together with the overlay.
void forming_blur(
    Painter& p,
    const Rect& rect,
    const Corner& corner,
    float radius,
    float presence);

/// Shows `text` in a small bubble above `anchor` after the pointer rests on
/// it. Call it every frame the anchor is hovered.
void tooltip(Context& ctx, const Id& id, const Rect& anchor, std::string_view text);

}  // namespace fluido
