// Port of widgets/window.rs: draggable, collapsible glass windows. This is
// the internal Window widget; the native window of the application host is
// a separate type.

#pragma once

#include <fluido/animation.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/icon.hpp>
#include <fluido/material.hpp>
#include <fluido/paint.hpp>
#include <fluido/text.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/press.hpp>

#include <array>
#include <cmath>

namespace fluido {

/// Draggable, collapsible glass window shown above the content.
class Window {
  public:
    /// Creates a window. The title also identifies it, so keep it unique.
    explicit Window(std::string_view title)
        : title_(title) {}

    /// Sets where the window first appears.
    Window& set_pos(const Vec2& pos) {
        pos_ = pos;
        return *this;
    }
    /// Sets the width. The height follows the content.
    Window& set_width(float width) {
        width_ = width;
        return *this;
    }
    /// Adds a close button that sets `open` to `false`. The window shows
    /// while `*open` is `true`.
    Window& set_open(bool* open) {
        open_ = open;
        return *this;
    }

    /// Shows the window with the content drawn by `f`.
    template <typename F>
    void show(Context& ctx, F&& f) {
        const Id id = Id::make("window", title_);
        State s = ctx.try_get<State>(id).value_or(
            State{pos_, Vec2::ZERO(), 0.0f, Spring::make(0.0f), Spring::make(0.0f), false});
        const bool open = open_ ? *open_ : true;
        const Tuning tune = open ? Tuning::make(0.44f, 0.70f) : Tuning::make(0.26f, 1.0f);
        if (s.t.step(open ? 1.0f : 0.0f, ctx.tuning(tune), ctx.dt)) {
            ctx.request_repaint();
        }
        if (s.t.value < 0.005f && !open) {
            ctx.set(id, s);
            return;
        }
        const std::size_t layer = ctx.layer(id, Order::Window);
        constexpr float bar_h = 46.0f;
        if (s.fold.step(
                s.folded ? 1.0f : 0.0f,
                ctx.tuning(Tuning::make(0.40f, 0.80f)),
                ctx.dt)) {
            ctx.request_repaint();
        }
        const float full_h = std::max(s.h, bar_h);
        const float h = lerp(full_h, bar_h, s.fold.value);
        const float k = s.t.value;
        Rect r = Rect::from_min_size(s.pos, vec2(width_, h));
        const Rect bar = Rect::from_min_size(r.min, vec2(width_, bar_h));
        ctx.interact(id.with("block"), r, Rect::EVERYTHING(), layer, Sense::Click);
        const Response drag =
            ctx.interact(id.with("bar"), bar, Rect::EVERYTHING(), layer, Sense::Drag);
        if (drag.held && drag.pointer) {
            if (drag.pressed) {
                s.grab = *drag.pointer - s.pos;
            }
            s.pos = *drag.pointer - s.grab;
        }
        if (drag.double_clicked) {
            s.folded = !s.folded;
        }
        s.pos = Rect::from_min_size(s.pos, vec2(width_, bar_h))
                     .clamp_inside(ctx.screen)
                     .min;
        // The window is rigid, everything in it moves as one. Lifting it
        // only deepens its shadow.
        const float held = std::max(ctx.animate_bool(id.with("held"), drag.held, Tuning::SMOOTH()), 0.0f);
        r = Rect::from_min_size(s.pos, r.size()).snap(ctx.pixels_per_point);
        const Rect body = std::abs(k - 1.0f) < 0.001f
                              ? r
                              : r.scale_from_center(lerp(0.82f, 1.0f, k), lerp(0.82f, 1.0f, k));
        Glass g = Glass::make(body, Corner::radius_of(26.0f), ctx.theme.thick).with_presence(k);
        g.material.shadow *= 1.0f + 0.35f * held;
        g.material.shadow_y *= 1.0f + 0.3f * held;
        const Backdrop a = ctx.prepare_glass(id, g, false);
        const float op = smoothstep(0.3f, 0.9f, k);
        auto title =
            ctx.text.layout(title_, TextStyle::make(14.0f).with_weight(Weight::Semibold));
        const Surface surf = a.surface();
        {
            Painter p = ctx.painter(layer, Rect::EVERYTHING());
            p.glass(g);
            p.opacity = op;
            p.text_centered(
                Rect::from_min_size(r.min, vec2(width_, bar_h)), title,
                surf.text_color(), 1.0f);
        }

        // Close and collapse buttons.
        const auto mk = [&](float x) {
            return Rect::from_center_size(
                vec2(x, r.min.y + bar_h * 0.5f), Vec2::splat(24.0f));
        };
        bool close = false;
        std::array<std::pair<Rect, std::uint8_t>, 2> spots = {
            {{mk(r.max.x - 24.0f), 1}, {mk(r.min.x + 24.0f), 0}}};
        const std::size_t n_spots = open_ ? 2 : 1;
        for (std::size_t i = 0; i < n_spots; ++i) {
            const auto& [cr, what] = spots[i];
            const Response res =
                ctx.interact(id.with("btn", what), cr, Rect::EVERYTHING(), layer, Sense::Click);
            const PressEffect gel = PressEffect::update(ctx, res, 1.0f);
            Painter p = ctx.painter(layer, Rect::EVERYTHING());
            p.opacity = op;
            p.fill(gel.rect, Corner::capsule(), surf.fill_color().fade(1.0f + gel.hover));
            if (what == 0) {
                p.icon(gel.rect.center(), 13.0f * gel.scale, Icon::Close, surf.text_color());
                close = close || res.clicked;
            } else {
                const Icon i = s.folded ? Icon::ChevronDown : Icon::ChevronUp;
                p.icon(gel.rect.center(), 13.0f * gel.scale, i, surf.text_color());
                if (res.clicked) {
                    s.folded = !s.folded;
                }
            }
        }
        if (s.fold.value < 0.995f) {
            const Rect inner{
                vec2(r.min.x + 18.0f, r.min.y + bar_h),
                vec2(r.max.x - 18.0f, 1.0e5f)};
            Ui ui(ctx, layer, id, inner);
            ui.clip = Rect{body.min, vec2(body.max.x, r.min.y + h)};
            ui.surface = surf;
            ui.opacity = op * std::clamp(1.0f - s.fold.value, 0.0f, 1.0f);
            ui.enabled = open;
            f(ui);
            const float used = ui.used().height() + bar_h + 18.0f;
            if (std::abs(used - s.h) > 0.5f) {
                s.h = used;
                ctx.request_relayout();
            }
        }
        ctx.set(id, s);
        if (close && open_) {
            *open_ = false;
            ctx.request_repaint();
        }
    }

  private:
    std::string_view title_;
    Vec2 pos_ = vec2(80.0f, 80.0f);
    float width_ = 280.0f;
    bool* open_ = nullptr;

    /// Persistent window state, stored in the context under the window id.
    struct State {
        Vec2 pos;
        Vec2 grab;
        float h = 0.0f;
        Spring t;
        Spring fold;
        bool folded = false;
    };
};

}  // namespace fluido
