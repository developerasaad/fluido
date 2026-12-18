// Port of widgets/toast.rs.

#include "toast.hpp"

#include "rendering/draw_data.hpp"

#include <fluido/context.hpp>
#include <fluido/material.hpp>
#include <fluido/paint.hpp>
#include <fluido/text.hpp>

#include <algorithm>
#include <limits>

namespace fluido::detail {

void show_toasts(Context& ctx) {
    std::vector<ToastState> list = ctx.take_toasts();
    if (list.empty()) {
        return;
    }
    const std::size_t layer = ctx.layer(Id::make("toasts"), Order::Toast);
    const double now = ctx.time;
    float y = 24.0f;
    const std::size_t n = list.size();
    std::vector<GlassShape> shapes;
    struct Face {
        Rect rect;
        std::shared_ptr<const TextLayout> layout;
        std::optional<Icon> icon;
        float t;
        float icon_width;
    };
    std::vector<Face> faces;
    bool moving = false;
    double next_hide = std::numeric_limits<double>::max();

    for (std::size_t i = 0; i < list.size(); ++i) {
        ToastState& t = list[i];
        if (!t.born) {
            t.born = now;
            t.key = static_cast<std::uint64_t>(now * 1000.0) + i;
        }
        const double age = now - *t.born;
        const bool show = age < 2.6 && i + 4 > n;
        const Tuning tune =
            show ? Tuning::make(0.46f, 0.70f) : Tuning::make(0.30f, 1.0f);
        moving |= t.t.step(show ? 1.0f : 0.0f, ctx.tuning(tune), ctx.dt);
        moving |= t.y.step_within(y, ctx.tuning(Tuning::SMOOTH()), ctx.dt, POINTS);
        if (show) {
            next_hide = std::min(next_hide, 2.6 - age);
        }
        auto layout =
            ctx.text.layout(t.text, TextStyle::make(14.0f).with_weight(Weight::Semibold));
        const float iw = t.icon ? 28.0f : 0.0f;
        const Vec2 full = vec2(layout->size.x + iw + 40.0f, 46.0f);
        // Starts as a small drop at the top edge.
        const Vec2 size = vec2(
            fluido::lerp(46.0f, full.x, t.t.value),
            fluido::lerp(34.0f, full.y, std::min(t.t.value, 1.1f)));
        const float cy = fluido::lerp(-30.0f, t.y.value + 23.0f, t.t.value);
        const Rect r =
            Rect::from_center_size(vec2(ctx.screen.center().x, cy), size.max(Vec2::splat(8.0f)));
        shapes.push_back(GlassShape::make(r, Corner::capsule()));
        faces.push_back(Face{r, std::move(layout), t.icon, t.t.value, iw});
        if (show) {
            y += 54.0f;
        }
    }

    const auto still_alive = [now](const ToastState& t) {
        return (t.born && now - *t.born < 2.6) || t.t.value > 0.01f;
    };
    list.erase(
        std::remove_if(
            list.begin(),
            list.end(),
            [&](const ToastState& t) { return !still_alive(t); }),
        list.end());
    // A toast that rests needs no frames until it leaves.
    if (moving || next_hide == std::numeric_limits<double>::max()) {
        ctx.request_repaint();
    } else {
        ctx.request_repaint_after(std::chrono::duration<double>(std::max(next_hide, 0.001)));
    }

    Glass glass = Glass::group(std::move(shapes), ctx.theme.thick).with_fuse(5.0f);
    glass.material.shadow_radius = 22.0f;
    glass.material.blur = 6.0f;
    const Backdrop a = ctx.prepare_glass(Id::make("toasts"), glass, false);
    const Color c = a.surface().text_color();
    Painter p = ctx.painter(layer, Rect::EVERYTHING());
    p.glass(glass);
    for (const Face& face : faces) {
        const float k = smoothstep(0.45f, 0.95f, face.t);
        const float x = face.rect.center().x - (face.layout->size.x + face.icon_width) * 0.5f;
        if (face.icon) {
            p.icon(
                vec2(x + 9.0f, face.rect.center().y), 19.0f, *face.icon, c.fade(k));
        }
        p.text(
            vec2(x + face.icon_width, face.rect.center().y - face.layout->size.y * 0.5f),
            face.layout, c.fade(k));
    }
    ctx.put_toasts(std::move(list));
}

}  // namespace detail
