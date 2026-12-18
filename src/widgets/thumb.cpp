#include <fluido/widgets/thumb.hpp>
#include <fluido/widgets/press.hpp>

#include <cmath>

namespace fluido {

namespace {

constexpr float TAU = 6.283185307179586476925286766559f;

}  // namespace

// --- ThumbFlex ---------------------------------------------------------------

const ThumbFlex ThumbFlex::THUMB = ThumbFlex{
    Tuning::make(0.628f, 0.5f), 0.159f, 2.4f, 1.0f, Tuning::make(0.36f, 0.76f)};

const ThumbFlex ThumbFlex::BLOB = ThumbFlex{
    Tuning::make(0.42f, 0.90f), 0.16f, 2.3f, 1.0f, Tuning::make(0.20f, 0.95f)};

ThumbFlex ThumbFlex::liquid(float liquidity) const {
    const float l = liquidity < 0.0f ? 0.0f : (liquidity > 1.0f ? 1.0f : liquidity);
    float amount;
    float response;
    float damping;
    if (l <= 0.5f) {
        const float t = l / 0.5f;
        amount = this->amount * t;
        response = fluido::lerp(0.25f, this->chase.response, t);
        damping = fluido::lerp(1.0f, this->chase.damping, t);
    } else {
        const float t = (l - 0.5f) / 0.5f;
        amount = this->amount * (1.0f + 0.6f * t);
        response = this->chase.response * (1.0f + 1.4f * t);
        damping = this->chase.damping * (1.0f - 0.35f * t);
    }
    ThumbFlex out = *this;
    out.chase = Tuning::make(response, damping);
    out.amount = amount;
    return out;
}

// --- drag_target --------------------------------------------------------------

namespace {

struct Grab {
    float off = 0.0f;
    bool on = false;
};

}  // namespace

std::optional<float> drag_target(
    Context& ctx,
    const Id& id,
    const Response& r,
    float ox,
    float pos,
    float lo,
    float hi,
    float limit) {
    Grab g = ctx.get<Grab>(id);
    std::optional<float> out;
    if (r.held && r.pointer) {
        if (r.pressed) {
            g = Grab{0.0f, true};
            if (std::abs(r.pointer->x - ox - pos) < limit * 2.5f) {
                g.off = r.pointer->x - ox - pos;
            }
        }
        if (g.on) {
            const float x = r.pointer->x - ox - g.off;
            const float clamped = x < lo ? lo : (x > hi ? hi : x);
            const float over = x - clamped;
            out = clamped + rubber_band(over, limit);
        }
    } else {
        g.on = false;
    }
    ctx.set(id, g);
    return out;
}

// --- Thumb --------------------------------------------------------------------

ThumbFrame Thumb::step(
    Context& ctx,
    float target,
    const Tuning& follow,
    bool raised,
    const Vec2& rest,
    const Vec2& lifted) {
    // Larger controls travel further for the same feel.
    const float k = [](float v) { return v < 1.0f ? 1.0f : (v > 3.0f ? 3.0f : v); }(
        rest.y / 24.0f);
    ThumbFlex scaled = ThumbFlex::THUMB;
    scaled.at = ThumbFlex::THUMB.at * k;
    ThumbFlex flex = scaled.liquid(ctx.theme.lens.liquidity);
    return step_flex(ctx, target, follow, raised, rest, lifted, flex);
}

ThumbFrame Thumb::step_flex(
    Context& ctx,
    float target,
    const Tuning& follow,
    bool raised,
    const Vec2& rest,
    const Vec2& lifted,
    const ThumbFlex& flex) {
    const float dt = ctx.dt;
    const Tuning follow_tuned = ctx.tuning(follow);
    bool moving = pos.step_within(target, follow_tuned, dt, POINTS);
    // Stay up until nearly home.
    const bool far = std::abs(pos.value - target) > rest.x * 0.18f;
    const bool up = raised || (far && lift.value > 0.3f);
    const Tuning t = up ? Tuning::make(0.27f, 0.72f) : flex.settle;
    moving |= lift.step(up ? 1.0f : 0.0f, ctx.tuning(t), dt);
    const float lift_value = std::max(lift.value, 0.0f);
    const Vec2 base = rest.lerp(lifted, lift_value);
    // The chase is a speed in points per second and shows only through its
    // rate of change, as a stretch. It stops once what is left of it
    // changes the size by less than its precision in points.
    const float stretch =
        std::max(base.x, base.y) * flex.amount / (flex.at * 1000.0f) * (0.2f + 0.8f * std::min(lift_value, 1.0f));
    const float rate = TAU / std::max(flex.chase.response, 0.01f);
    const float precision = POINTS / std::max(stretch * rate, 1e-6f);
    moving |= chase.step_within(pos.velocity, flex.chase, dt, precision);
    if (moving) {
        ctx.request_repaint();
    }
    const float u = chase.velocity / 1000.0f;
    const float s = ctx.theme.reduce_motion
        ? 0.0f
        : flex.amount * std::tanh(u / flex.at);
    const float w = 1.0f + s * (0.2f + 0.8f * std::min(lift_value, 1.0f));
    ThumbFrame f;
    f.size = vec2(
        base.x * std::pow(w, flex.width),
        base.y / w);
    f.base = base;
    f.lift = lift_value;
    f.bend = [](float v) { return v < -0.35f ? -0.35f : (v > 0.35f ? 0.35f : v); }(
        pos.velocity / 1800.0f);
    f.at_rest = !moving && !raised;
    return f;
}

// --- drawing helpers ------------------------------------------------------------

Rect thumb_rect(const Context& ctx, const Vec2& center, const ThumbFrame& f) {
    const Rect r = Rect::from_center_size(center, f.size);
    return f.at_rest ? r.snap(ctx.pixels_per_point) : r;
}

Glass thumb_glass(const Context& ctx, const Rect& rect, const ThumbFrame& f, Color knob, float k) {
    Material lens = ctx.theme.lens.scaled(k);
    // Less clear glass: a light veil and a calmer bend.
    const float veil = ctx.theme.tint_above_default() * 0.75f;
    lens.light_range.first = fluido::lerp(lens.light_range.first, 0.62f, veil);
    lens.dark_range.first = fluido::lerp(lens.dark_range.first, 0.30f, veil);
    lens.refraction *= 1.0f - 0.35f * veil;
    lens.dispersion *= 1.0f - 0.6f * veil;
    Material rest = lens;
    rest.refraction = 0.0f;
    rest.outer_refraction = 0.0f;
    rest.dispersion = 0.0f;
    rest.blur = 9.0f;
    rest.inner_glow = 0.0f;
    rest.inner_shadow = 0.0f;
    rest.dark_edge = 0.0f;
    rest.rim = 1.0f;
    rest.rim_base = 0.3f;
    rest.rim_width = 0.6f * std::sqrt(std::max(k, 1.0f));
    rest.light_spill = 0.0f;
    rest.shadow = 0.15f;
    rest.shadow_radius = 9.0f * k;
    rest.shadow_y = 2.5f * k;
    rest.shadow_tint = 0.0f;
    rest.tint = knob;
    rest.tint_follow = 0.0f;
    const float t = f.lift < 0.0f ? 0.0f : (f.lift > 1.0f ? 1.0f : f.lift);
    Material m = rest.lerp(lens, t);
    // The knob turns clear early in the lift, the lens keeps growing after.
    m.tint = knob.fade(std::pow(std::max(1.0f - t * 1.35f, 0.0f), 1.2f));
    m.tint_follow = 0.0f;
    m.blur = fluido::lerp(9.0f, lens.blur, std::min(t * 1.1f, 1.0f));
    Glass g = Glass::make(rect, Corner::capsule(), m);
    g.light_bend = f.bend;
    g.darkness = ctx.theme.dark ? 1.0f : 0.0f;
    return g;
}

Thumb load_thumb(Context& ctx, const Id& id) {
    return ctx.get<Thumb>(id.with("droplet"));
}

void store_thumb(Context& ctx, const Id& id, const Thumb& d) {
    ctx.set(id.with("droplet"), d);
}

}  // namespace fluido
