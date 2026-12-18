#include <fluido/widgets/press.hpp>

#include <cmath>

namespace fluido {

float rubber_band(float distance, float limit) {
    const float a = std::abs(distance) * 0.55f;
    const float sign = distance < 0.0f ? -1.0f : (distance > 0.0f ? 1.0f : 0.0f);
    return sign * (1.0f - 1.0f / (a / limit + 1.0f)) * limit;
}

PressEffect PressEffect::update(Context& ctx, const Response& r, float strength) {
    State s = ctx.get<State>(r.id);
    const float dt = ctx.dt;
    const bool held = r.held;
    const Rect rest = r.rect;
    const float motion = ctx.theme.reduce_motion ? 0.0f : strength;
    Vec2 pull = Vec2::ZERO();
    if (held && r.pointer) {
        const Vec2 d = *r.pointer - ctx.input.press_origin;
        const float lim = [](float v) { return v < 8.0f ? 8.0f : (v > 18.0f ? 18.0f : v); }(
            rest.height() * 0.42f);
        pull = vec2(rubber_band(d.x, lim), rubber_band(d.y, lim));
    }
    const bool inside = held && r.hovered;
    // The release settles with a single soft give rather than a wobble, so
    // labels that grow with the surface do not shake on the way down.
    bool shaped = s.press.step(
        held ? (inside ? 1.0f : 0.55f) : 0.0f,
        ctx.tuning(held ? Tuning::make(0.24f, 0.78f) : Tuning::make(0.40f, 0.80f)),
        dt);
    shaped |= s.pull.step(
        pull, ctx.tuning(Tuning::make(held ? 0.16f : 0.42f, 0.62f)), dt);
    if (held && r.pointer) {
        if (r.pressed || s.glow.value < 0.05f) {
            s.glow_at = *r.pointer - rest.center();
        } else {
            // Follows the finger a little, staying on the control.
            const Vec2 half = rest.size() * 0.5f;
            const Vec2 to = (*r.pointer - rest.center()).max(-half).min(half);
            s.glow_at = s.glow_at.lerp(to, 0.25f);
        }
    }
    const bool glowing = s.glow.step(
        held ? 1.0f : 0.0f,
        ctx.tuning(held ? Tuning::make(0.16f, 1.0f) : Tuning::make(0.55f, 1.0f)),
        dt);
    const bool moving = s.hover.step(
        r.hovered ? 1.0f : 0.0f, Tuning::SNAP(), dt);
    const bool any_moving = moving | shaped | glowing;
    if (any_moving) {
        ctx.request_repaint();
    }
    ctx.set(r.id, s);

    const Vec2 size = rest.size();
    // Grow by a fixed amount rather than a factor, so wide controls do not
    // balloon.
    const float grow = std::min(size.y * 0.16f, 7.0f) * s.press.value * motion;
    const Vec2 p = s.pull.value() * motion;
    const Vec2 stretch =
        vec2(std::abs(p.x) * 0.55f - std::abs(p.y) * 0.22f,
             std::abs(p.y) * 0.55f - std::abs(p.x) * 0.22f);
    const Rect gel_rect = Rect::from_center_size(
        rest.center() + p * 0.5f,
        (size + Vec2::splat(grow) + stretch).max(Vec2::splat(4.0f)));

    PressEffect out;
    // Exact at rest, so edges stay on whole pixels.
    out.rect = (shaped || held) ? gel_rect : rest;
    // Content never shrinks below its size at rest, even while the surface
    // gives a little past it.
    out.scale = 1.0f + std::max(grow, 0.0f) / std::max(size.y, 1.0f) * 0.45f;
    out.amount = s.press.value;
    out.hover = s.hover.value;
    out.bend = p.x * 0.018f;
    out.glow =
        (s.glow.value > 0.003f && strength > 0.0f)
            ? std::make_optional(std::make_pair(
                  gel_rect.center()
                      + s.glow_at * (gel_rect.size().x / std::max(size.x, 1.0f)),
                  [](float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }(
                      s.glow.value)))
            : std::nullopt;
    return out;
}

void PressEffect::apply(Glass& glass) const {
    const float press = std::max(amount, 0.0f);
    glass.brightness = 0.02f * press;
    glass.glow = glow;
    glass.light_bend = bend;
    glass.material.refraction *= 1.0f + 0.25f * press;
    glass.material.shadow *= 1.0f + 0.35f * press;
}

}  // namespace fluido
