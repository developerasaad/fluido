// Port of widgets/dialog.rs: alerts, modal panels and sheets.

#pragma once

#include <fluido/animation.hpp>
#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/input.hpp>
#include <fluido/material.hpp>
#include <fluido/paint.hpp>
#include <fluido/text.hpp>
#include <fluido/theme.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/button.hpp>
#include <fluido/widgets/popup.hpp>
#include <fluido/widgets/press.hpp>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>
#include <vector>

namespace fluido {

/// Alert in the middle of the window. Returns the index of the clicked
/// button. The last button is the primary one.
std::optional<std::size_t> alert(
    Context& ctx,
    const Id& id,
    bool* open,
    std::string_view title,
    std::string_view message,
    const std::vector<std::string_view>& buttons);

/// Centered glass panel over a dimmed window.
template <typename F>
void modal(Context& ctx, const Id& id, bool* open, float width, F&& f) {
    struct State {
        Spring t;
        float h = 0.0f;
        bool init = false;
    };
    State s = ctx.get<State>(id);
    if (!s.init) {
        s.t = Spring::make(0.0f);
        s.init = true;
    }
    const Tuning tune = *open ? Tuning::make(0.42f, 0.72f) : Tuning::make(0.28f, 1.0f);
    if (s.t.step(*open ? 1.0f : 0.0f, ctx.tuning(tune), ctx.dt)) {
        ctx.request_repaint();
    }
    const float t = s.t.value;
    if (t < 0.004f && !*open) {
        ctx.set(id, s);
        return;
    }
    const float k = std::clamp(t, 0.0f, 1.0f);
    const std::size_t layer = ctx.layer(id, Order::Modal);
    const Rect screen = ctx.screen;
    ctx.interact(id.with("dim"), screen, Rect::EVERYTHING(), layer, Sense::Click);
    const float h = std::max(s.h, 80.0f);
    const float scale = lerp(1.16f, 1.0f, t);
    const Rect r = Rect::from_center_size(screen.center(), vec2(width, h) * scale);
    Glass g = Glass::make(r, Corner::radius_of(30.0f), ctx.theme.thick).with_presence(k);
    g.material.blur *= 1.4f;
    const Backdrop a = ctx.prepare_glass(id, g, false);
    {
        Painter p = ctx.painter(layer, screen.expand(64.0f));
        p.fill(screen.expand(64.0f), 0.0f, Color::black(0.28f * k));
        p.glass(g);
    }
    const Rect inner = Rect::from_center_size(screen.center(), vec2(width, h)).shrink(20.0f);
    Ui ui(ctx, layer, id, inner);
    ui.max_rect.max.y = 1.0e5f;
    ui.opacity = smoothstep(0.35f, 1.0f, k);
    ui.surface = a.surface();
    ui.enabled = *open;
    f(ui);
    const float used = ui.used().height() + 40.0f;
    // The content comes into focus as the panel forms, and the blur fades
    // out with the panel when it closes.
    const float blur = BLUR_WHILE_FORMING * (1.0f - smoothstep(0.35f, 1.0f, k));
    Painter blur_painter = ctx.painter(layer, screen);
    forming_blur(blur_painter, r.shrink(2.0f), Corner::radius_of(28.0f), blur, k);
    if (std::abs(used - s.h) > 0.5f) {
        s.h = used;
        ctx.request_relayout();
    }
    ctx.set(id, s);
    if (*open && ctx.input.take_key(Key::Escape())) {
        *open = false;
    }
}

/// Panel that rises from the bottom edge and can be flicked away.
template <typename F>
void sheet(Context& ctx, const Id& id, bool* open, float width, float height, F&& f) {
    struct State {
        Spring y;
        float drag = 0.0f;
        bool init = false;
    };
    State s = ctx.get<State>(id);
    if (!s.init) {
        s.y = Spring::make(1.0f);
        s.init = true;
    }
    const Rect screen = ctx.screen;
    const float travel = height + 40.0f;
    const std::size_t layer = ctx.layer(id, Order::Modal);
    const float target = *open ? s.drag / travel : 1.0f;
    const Tuning tune =
        s.drag != 0.0f ? Tuning::make(0.08f, 1.0f) : Tuning::make(0.42f, 0.82f);
    if (s.y.step(target, ctx.tuning(tune), ctx.dt)) {
        ctx.request_repaint();
    }
    if (s.y.value > 0.998f && !*open) {
        s.drag = 0.0f;
        ctx.set(id, s);
        return;
    }
    const float k = std::clamp(1.0f - s.y.value, 0.0f, 1.0f);
    const float top = screen.max.y - height - 14.0f + s.y.value * travel;
    const Rect r = Rect::from_min_size(
        vec2(screen.center().x - width * 0.5f, top), vec2(width, height));
    const Response dim =
        ctx.interact(id.with("dim"), screen, Rect::EVERYTHING(), layer, Sense::Click);
    ctx.interact(id.with("block"), r, Rect::EVERYTHING(), layer, Sense::Hover);
    const Rect grip = Rect::from_min_size(r.min, vec2(width, 34.0f));
    const Response gr =
        ctx.interact(id.with("grip"), grip, Rect::EVERYTHING(), layer, Sense::Drag);
    if (gr.held) {
        const float d = ctx.pointer_or(Vec2::ZERO()).y - ctx.input.press_origin.y;
        s.drag = d < 0.0f ? rubber_band(d, 24.0f) : d;
    }
    if (gr.released) {
        if (s.drag > height * 0.28f) {
            *open = false;
        }
        s.drag = 0.0f;
    }
    if (dim.clicked) {
        *open = false;
    }
    // The sheet stretches a little when pulled up.
    const float stretch = std::max(-s.y.value * travel, 0.0f);
    const Rect body{r.min, vec2(r.max.x, r.max.y + stretch)};
    Glass g =
        Glass::make(body, Corner::radius_of(34.0f), ctx.theme.thick).with_presence(std::max(k, 0.4f));
    const Backdrop a = ctx.prepare_glass(id, g, false);
    {
        Painter p = ctx.painter(layer, screen.expand(64.0f));
        p.fill(screen.expand(64.0f), 0.0f, Color::black(0.22f * k));
        p.glass(g);
    }
    const Color c = a.surface().tertiary_color();
    {
        Painter p = ctx.painter(layer, screen.expand(64.0f));
        p.fill(
            Rect::from_center_size(vec2(r.center().x, r.min.y + 12.0f), vec2(40.0f, 5.0f)),
            Corner::capsule(), c);
    }
    const Rect inner{r.min + vec2(24.0f, 34.0f), r.max - vec2(24.0f, 20.0f)};
    Ui ui(ctx, layer, id, inner);
    ui.surface = a.surface();
    ui.clip = body;
    f(ui);
    // The content comes into focus as the sheet arrives, but stays sharp
    // while the sheet is dragged.
    if (s.drag == 0.0f) {
        const float blur = BLUR_WHILE_FORMING * (1.0f - smoothstep(0.5f, 1.0f, k));
        Painter blur_painter = ctx.painter(layer, screen);
        forming_blur(blur_painter, body.shrink(2.0f), Corner::radius_of(32.0f), blur, k);
    }
    ctx.set(id, s);
    if (*open && ctx.input.take_key(Key::Escape())) {
        *open = false;
    }
}

inline std::optional<std::size_t> alert(
    Context& ctx,
    const Id& id,
    bool* open,
    std::string_view title,
    std::string_view message,
    const std::vector<std::string_view>& buttons) {
    std::optional<std::size_t> out;
    const float w = 300.0f;
    modal(ctx, id, open, w, [&](Ui& ui) {
        ui.align = Align::Center;
        ui.subheading(title);
        const Color c = ui.surface.secondary_color();
        const TextStyle st =
            TextStyle::make(ui.ctx->theme.body_size).with_align(TextAlign::Center);
        ui.styled_text(message, st, c);
        ui.space(8.0f);
        const std::size_t n = std::max(buttons.size(), std::size_t{1});
        const float gap = 10.0f;
        const float bw =
            (ui.available_width() - gap * (static_cast<float>(n) - 1.0f)) / static_cast<float>(n);
        ui.spacing = gap;
        ui.horizontal([&](Ui& row) {
            for (std::size_t i = 0; i < buttons.size(); ++i) {
                const ButtonKind kind =
                    i + 1 == n ? ButtonKind::Prominent : ButtonKind::Glass;
                Button b(buttons[i]);
                b.set_kind(kind).set_width(bw);
                if (row.add(b).clicked) {
                    out = i;
                }
            }
        });
    });
    if (out) {
        *open = false;
    }
    return out;
}

}  // namespace fluido
