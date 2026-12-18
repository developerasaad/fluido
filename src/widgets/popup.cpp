#include <fluido/widgets/popup.hpp>

#include <algorithm>
#include <cmath>

namespace fluido {

namespace {

struct PopupState {
    SpringRect shape;
    Spring t;
    Vec2 size;
    bool live = false;
    Vec2 anchor;
    /// Frame in which it opened, so the opening click does not close it.
    std::uint64_t born = 0;
};

PopupState default_popup() {
    PopupState s;
    s.t = Spring::make(0.0f);
    return s;
}

/// Below the anchor if it fits, otherwise above, always inside the screen.
Rect place(const Rect& anchor, const Vec2& size, const Rect& screen) {
    const bool below = anchor.max.y + 6.0f + size.y <= screen.max.y - 8.0f;
    const float y = (below || anchor.min.y - size.y < 8.0f) ? anchor.min.y
                                                            : anchor.max.y - size.y;
    const float x = anchor.center().x > screen.center().x ? anchor.max.x - size.x
                                                          : anchor.min.x;
    return Rect::from_min_size(vec2(x, y), size).clamp_inside(screen.shrink(8.0f));
}

}  // namespace

float popup_progress(Context& ctx, const Id& id) {
    const PopupState s = ctx.get<PopupState>(id.with("popup"));
    if (s.live) {
        return std::clamp(s.t.value, 0.0f, 1.0f);
    }
    return 0.0f;
}

void popup(
    Context& ctx,
    const Id& id,
    const Rect& anchor,
    float width,
    const std::function<void(Ui&)>& f) {
    const bool open = ctx.popup_open(id);
    const Id key = id.with("popup");
    PopupState s = ctx.get<PopupState>(key);
    if (!open && !s.live) {
        return;
    }
    if (open && !s.live) {
        PopupState fresh = default_popup();
        fresh.shape = SpringRect::make(anchor);
        fresh.size = s.size;
        fresh.live = true;
        fresh.anchor = anchor.min;
        fresh.born = ctx.frame;
        s = fresh;
    }
    // Stay glued to an anchor that scrolls or moves with its window.
    const Vec2 carried = anchor.min - s.anchor;
    s.anchor = anchor.min;
    s.shape.center.x.value += carried.x;
    s.shape.center.y.value += carried.y;
    const float dt = ctx.dt;
    const Vec2 size = s.size == Vec2::ZERO() ? vec2(width, 60.0f) : s.size;
    const Rect full = place(anchor, size, ctx.screen);
    const Rect target = open ? full : anchor;
    const Tuning pt = open ? ctx.tuning(Tuning::make(0.36f, 0.80f))
                           : ctx.tuning(Tuning::make(0.30f, 0.95f));
    const Tuning st = open ? ctx.tuning(Tuning::make(0.40f, 0.72f))
                           : ctx.tuning(Tuning::make(0.30f, 0.95f));
    bool moving = s.shape.step_within(target, pt, st, dt, POINTS);
    moving |= s.t.step(
        open ? 1.0f : 0.0f,
        ctx.tuning(Tuning::make(open ? 0.30f : 0.24f, 1.0f)),
        dt);
    // A closing popup is gone once it has faded out, even if its shape is
    // still a fraction of a point from the anchor.
    if (!open && (!moving || s.t.value < 0.01f)) {
        s.live = false;
        ctx.set(key, s);
        ctx.request_repaint();
        return;
    }
    if (moving) {
        ctx.request_repaint();
    }
    const float t = std::clamp(s.t.value, 0.0f, 1.0f);
    const Rect shape = s.shape.rect();
    const std::size_t layer = ctx.layer(key, Order::Popup);
    ctx.interact(key.with("block"), shape, Rect::EVERYTHING(), layer, Sense::Hover);

    const Material m = ctx.theme.regular.lerp(ctx.theme.thick, t);
    const float radius =
        std::min(fluido::lerp(anchor.height() * 0.5f, 22.0f, t), shape.height() * 0.5f);
    // The bubble fades in and out over the same stretch in which the
    // control that opened it fades the other way, so the two cross over
    // instead of the bubble lingering on top.
    const float presence = popup_presence(t);
    Glass g = Glass::make(shape, Corner::radius_of(radius), m).with_presence(presence);
    const Backdrop a = ctx.prepare_glass(key, g, false);
    ctx.painter(layer, Rect::EVERYTHING()).glass(g);

    // Content is laid out at full size and revealed as the bubble opens.
    const float show = smoothstep(0.30f, 0.85f, t);
    Vec2 used = size;
    if (open || show > 0.01f) {
        const Rect clip = shape.shrink(1.0f);
        const Vec2 offset = (shape.center() - full.center()) * 0.6f;
        const Rect r = full.translate(offset);
        Ui ui(
            ctx, layer, key,
            Rect{r.min + vec2(8.0f, 8.0f), r.max - vec2(8.0f, 8.0f)});
        ui.max_rect.max.y = 1.0e5f;
        ui.clip = clip;
        ui.opacity = show;
        ui.surface = a.surface();
        ui.spacing = 2.0f;
        f(ui);
        used = vec2(width, ui.used().height() + 16.0f);
    }
    // The content comes into focus as the bubble opens. The blur fades with
    // the bubble, so it never outlasts it.
    const float blur = BLUR_WHILE_FORMING * (1.0f - smoothstep(0.30f, 0.95f, t));
    const Corner inside = Corner::radius_of(std::max(radius - 1.0f, 0.0f));
    Painter blur_painter = ctx.painter(layer, Rect::EVERYTHING());
    forming_blur(blur_painter, shape.shrink(1.0f), inside, blur, presence);
    if ((used - s.size).length() > 0.5f) {
        s.size = used;
        ctx.request_repaint();
    }
    const bool young = ctx.frame <= s.born + 1;
    ctx.set(key, s);
    if (open && !young) {
        const bool outside = ctx.pressed_outside(shape.union_with(anchor));
        if (outside || ctx.input.take_key(Key::Escape())) {
            ctx.set_popup(id, false);
        }
    }
}

void forming_blur(
    Painter& p,
    const Rect& rect,
    const Corner& corner,
    float radius,
    float presence) {
    if (radius < 0.5f || presence <= 0.001f) {
        return;
    }
    const float opacity = p.opacity;
    p.opacity = 1.0f;
    p.glass(
        Glass::make(rect, corner, Material::blur_only(radius)).with_presence(presence));
    p.opacity = opacity;
}

void tooltip(Context& ctx, const Id& id, const Rect& anchor, std::string_view text) {
    if (text.empty()) {
        return;
    }
    const Id key = id.with("tooltip");
    struct Since {
        double t = 0.0;
        std::uint64_t frame = 0;
    };
    Since s = ctx.get<Since>(key);
    if (s.frame + 1 < ctx.frame) {
        s.t = ctx.time;
    }
    s.frame = ctx.frame;
    ctx.set(key, s);
    const double wait = 0.45;
    if (ctx.input.down) {
        return;
    }
    const float t = std::clamp(
        static_cast<float>((ctx.time - s.t - wait) / 0.16), 0.0f, 1.0f);
    if (t < 1.0f) {
        ctx.request_repaint();
    }
    if (t <= 0.0f) {
        return;
    }
    auto l = ctx.text.layout(
        text, TextStyle::make(12.0f).with_weight(Weight::Medium));
    const Vec2 size = l->size + vec2(22.0f, 13.0f);
    Vec2 c = vec2(anchor.center().x, anchor.min.y - 8.0f - size.y * 0.5f);
    if (c.y - size.y * 0.5f < 6.0f) {
        c.y = anchor.max.y + 8.0f + size.y * 0.5f;
    }
    const Rect r = Rect::from_center_size(c, size).clamp_inside(ctx.screen.shrink(6.0f));
    const float e = smoothstep(0.0f, 1.0f, t);
    const Rect scaled = r.scale_from_center(0.9f + 0.1f * e, 0.9f + 0.1f * e);
    const std::size_t layer = ctx.layer(Id::make("tooltip"), Order::Tooltip);
    Glass g = Glass::make(scaled, Corner::capsule(), ctx.theme.thick).with_presence(e);
    g.material.shadow_radius = 14.0f;
    g.material.shadow_y = 5.0f;
    const Backdrop a = ctx.prepare_glass(key, g, false);
    Painter p = ctx.painter(layer, Rect::EVERYTHING());
    p.glass(g);
    p.text_centered(scaled, l, a.surface().text_color().fade(e), 1.0f);
}

}  // namespace fluido
