// Port of widgets/tab_bar.rs. See tab_bar.hpp.

#include <fluido/widgets/tab_bar.hpp>

#include <algorithm>
#include <cmath>

namespace fluido {

bool TabBar::show_at(Context& ctx, const Id& id, const Vec2& center) && {
    const std::size_t n = std::max(tabs_.size(), std::size_t{1});
    // Neighbouring selections overlap a little, as the pill is wider than
    // the distance between tabs.
    constexpr float pitch = 77.0f;
    constexpr Vec2 pill = vec2(86.0f, 54.0f);
    constexpr float pad = 4.0f;
    constexpr Vec2 blob = vec2(112.0f, 77.0f);
    const Vec2 size =
        vec2(pitch * static_cast<float>(n - 1), 0.0f) + pill + Vec2::splat(pad * 2.0f);
    const Rect bar = Rect::from_center_size(center, size).snap(ctx.pixels_per_point);
    const Vec2 bar_center = bar.center();
    const std::size_t layer = ctx.layer(id, Order::Bar);
    const Response r = ctx.interact(id, bar, Rect::EVERYTHING(), layer, Sense::Drag);
    ctx.focusable(id);
    if (r.hovered) {
        ctx.cursor = Cursor::Pointer;
    }
    const float ox = bar.min.x;
    const auto at = [&](std::size_t i) { return pad + pill.x * 0.5f + pitch * static_cast<float>(i); };
    const std::size_t before = *selected_;
    *selected_ = std::min(before, n - 1);
    Thumb d = load_thumb(ctx, id);
    const std::optional<float> dragged =
        drag_target(ctx, id, r, ox, d.pos.value, at(0), at(n - 1), 10.0f);
    const auto nearest = [&](float x) {
        const float i = std::round((x - at(0)) / pitch);
        return std::min(static_cast<std::size_t>(std::max(i, 0.0f)), n - 1);
    };
    if (r.released) {
        const float p = r.pointer ? r.pointer->x - ox : d.pos.value;
        const bool moved = std::abs(p + ox - ctx.input.press_origin.x) > 4.0f;
        *selected_ = moved ? nearest(d.pos.value) : nearest(p);
    }
    if (r.focused) {
        if (ctx.input.take_key(Key::Right())) {
            *selected_ = std::min(*selected_ + 1, n - 1);
        }
        if (ctx.input.take_key(Key::Left()) && *selected_ > 0) {
            --*selected_;
        }
    }
    for (std::size_t i = 0; i < tabs_.size(); ++i) {
        const Id tid = id.with("tab", i);
        if (ctx.access_requested(tid, Action::click())) {
            *selected_ = i;
        }
        const Rect cell = Rect::from_center_size(vec2(ox + at(i), bar_center.y), pill);
        if (Node* node = ctx.access_node(tid, Role::Tab, cell, layer)) {
            node->set_label(std::string(tabs_[i].label)).set_selected(*selected_ == i);
        }
    }
    const bool changed = before != *selected_;
    if (changed && d.lift.value < 0.3f) {
        d.lift.value = 0.31f;
    }
    const float target = dragged ? *dragged : at(*selected_);
    const Tuning follow = (dragged && !r.pressed) ? Tuning::make(0.12f, 0.94f)
                                                  : Tuning::make(0.30f, 0.90f);
    const ThumbFlex flex = ThumbFlex::BLOB.liquid(ctx.theme.blob.liquidity);
    const ThumbFrame f = d.step_flex(ctx, target, follow, r.held, pill, blob, flex);
    store_thumb(ctx, id, d);
    const float lift = std::clamp(f.lift, 0.0f, 1.0f);

    // The whole bar swells under the finger, contents included.
    const float press =
        std::max(ctx.animate_bool(id.with("press"), r.held, Tuning::make(0.30f, 0.74f)), 0.0f);
    const float sx = ctx.theme.reduce_motion ? 1.0f : 1.0f + 0.040f * press;
    const float sy = ctx.theme.reduce_motion ? 1.0f : 1.0f + 0.030f * press;
    const Rect body = press > 0.0f ? bar.scale_from_center(sx, sy) : bar;
    const auto to_x = [&](float x) { return bar_center.x + (x - size.x * 0.5f) * sx; };
    const Rect drop = thumb_rect(ctx, vec2(to_x(d.pos.value), bar_center.y), f);
    // Squeezed as a whole, so a tall blob keeps its flat top and bottom.
    const Corner round = Corner::stretched(f.base, lerp(2.18f, 2.3f, lift));

    // Light under the finger, which stays where it was when let go and
    // fades there.
    const float glow = ctx.animate(
        id.with("glow"), r.held ? 1.0f : 0.0f,
        r.held ? Tuning::make(0.16f, 1.0f) : Tuning::make(0.5f, 1.0f));
    Vec2 glow_at = ctx.get<Vec2>(id.with("glow at"));
    if (r.held && r.pointer) {
        glow_at = vec2(
                      std::clamp(r.pointer->x, body.min.x, body.max.x),
                      std::clamp(r.pointer->y, body.min.y, body.max.y))
                  - bar_center;
        ctx.set(id.with("glow at"), glow_at);
    }
    const Vec2 glow_pos = bar_center + glow_at;

    Glass g = Glass::make(body, Corner::capsule(), ctx.theme.regular);
    const Backdrop a = ctx.prepare_glass(id, g, true);
    g = g.with_glow(glow_pos, glow * lerp(0.5f, 0.2f, a.darkness));
    g.brightness = 0.03f * press;
    const Surface s = a.surface();
    Color accent = ctx.theme.accent;
    if (a.darkness > 0.5f) {
        accent = accent.lerp(Color::WHITE(), 0.15f);
    }
    // At the clearest setting the blob is pure glass. Towards tinted it gets
    // a milky body under the labels and bends less.
    const float veil = ctx.theme.tab_blob_veil();
    Material m = ctx.theme.blob;
    m.refraction *= 1.0f - 0.55f * veil;
    m.pinch *= 1.0f - 0.6f * veil;
    m.dispersion *= 1.0f - 0.7f * veil;
    m.inner_glow += 0.10f * veil;
    // The lens stays clear on dark glass, where light would turn it milky.
    Glass lens = Glass::make(drop, round, m)
                     .with_presence(lift)
                     .with_glow(glow_pos, glow * lerp(0.45f, 0.12f, a.darkness));
    lens.light_bend = f.bend;
    // The labels bend on their own, and only over the bar: the caps that
    // stand proud of it belong to the lens.
    Material label_m = ctx.theme.blob_labels;
    label_m.refraction *= 1.0f - 0.55f * veil;
    label_m.dispersion *= 1.0f - 0.7f * veil;
    Glass warp = Glass::make(drop, round, label_m).with_presence(lift);
    warp.light_bend = f.bend;
    const Rect inside = body.expand(-3.5f);
    const Color milk =
        Color::WHITE().lerp(Color::gray(0.30f), a.darkness).alpha(0.85f * veil * lift);
    const TextStyle small = TextStyle::make(10.5f).with_weight(Weight::Semibold);
    std::vector<std::shared_ptr<const TextLayout>> labels;
    labels.reserve(tabs_.size());
    for (const auto& t : tabs_) {
        labels.push_back(ctx.text.layout(t.label, small));
    }

    Painter p = ctx.painter(layer, Rect::EVERYTHING());
    p.glass(g);
    // The selection at rest is a flat shade of the bar, as on iOS 27:
    // slightly darker on light glass, much darker on dark glass.
    const Color pill_color = Color::black(lerp(0.09f, 0.50f, a.darkness));
    p.fill(drop, round, pill_color.fade(std::max(1.0f - lift * 1.5f, 0.0f)));
    p.fill(drop, round, milk);
    const auto draw = [&](Painter& p, Color c, float k) {
        for (std::size_t i = 0; i < labels.size(); ++i) {
            const Vec2 m = vec2(to_x(at(i)), bar_center.y);
            p.icon(m + vec2(0.0f, -7.5f) * k, 23.0f * k, tabs_[i].icon, c);
            const Rect lr = Rect::from_center_size(m + vec2(0.0f, 14.5f) * k, labels[i]->size);
            p.text_centered(lr, labels[i], c, k);
        }
    };
    const std::uint32_t out = p.add_mask(drop, round, true, Feather{});
    p.with_mask(out, [&](Painter& p) { draw(p, s.text_color(), 1.0f); });
    p.glass(lens);
    const std::uint32_t inm = p.add_mask(drop, round, false, Feather{});
    p.with_mask(inm, [&](Painter& p) { draw(p, accent, 1.0f + 0.18f * lift); });
    const std::uint32_t over = p.add_mask(
        inside, Corner::capsule(), false,
        Feather{6.0f, 6.0f, 6.0f, 6.0f});
    p.with_mask(over, [&](Painter& p) { p.glass(warp); });
    if (ctx.shows_focus(id)) {
        Painter fp = ctx.painter(layer, Rect::EVERYTHING());
        fp.stroke(body.expand(3.5f), Corner::capsule(), 2.5f, accent);
    }
    return changed;
}

}  // namespace fluido
