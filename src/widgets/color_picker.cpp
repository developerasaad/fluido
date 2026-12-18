// Port of widgets/color_picker.rs. See color_picker.hpp.

#include <fluido/widgets/color_picker.hpp>

#include <fluido/accessibility.hpp>
#include <fluido/animation.hpp>
#include <fluido/context.hpp>
#include <fluido/input.hpp>
#include <fluido/paint.hpp>
#include <fluido/theme.hpp>
#include <fluido/widgets/popup.hpp>
#include <fluido/widgets/press.hpp>

#include <cstdio>
#include <string>

namespace fluido {

namespace {

/// Hue remembered between frames, so a gray keeps its last colored hue.
struct Hue {
    float h = 0.0f;
    std::uint32_t hex = 0;
};

std::string hex_label(std::uint32_t hex) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%06X", hex);
    return buf;
}

}  // namespace

ColorPicker::ColorPicker(Color* color)
    : color_(color) {}

Response ColorPicker::ui(Ui& ui) {
    Response r = ui.allocate_response(vec2(46.0f, 30.0f), Sense::Click);
    ui.ctx->focusable(r.id);
    if (Node* n = ui.access(r.id, Role::ColorWell, r.rect)) {
        n->set_label("Color").set_value(hex_label(color_->to_hex()));
    }
    if (r.hovered) {
        ui.ctx->cursor = Cursor::Pointer;
    }
    const PressEffect gel = PressEffect::update(*ui.ctx, r, 1.0f);
    if (r.clicked) {
        ui.ctx->toggle_popup(r.id);
    }
    Material m = ui.ctx->theme.regular;
    m.tint = color_->alpha(0.95f);
    m.tint_follow = 0.4f;
    Glass g = Glass::make(gel.rect, Corner::capsule(), m);
    g.brightness = 0.02f * std::max(gel.amount, 0.0f);
    g.glow = gel.glow;
    ui.painter().glass(g);

    Hue hs = ui.ctx->get<Hue>(r.id);
    if (hs.hex != color_->to_hex()) {
        const auto [h, s, v] = color_->to_hsv();
        (void)v;
        // Keep the hue when the color has none.
        if (s > 0.01f) {
            hs.h = h;
        }
    }
    const std::uint32_t before = color_->to_hex();
    Color* color = color_;
    popup(*ui.ctx, r.id, gel.rect, 244.0f, [&](Ui& ui) {
        auto [h, s, v] = color->to_hsv();
        (void)h;
        const Response pad = ui.allocate_response(vec2(212.0f, 140.0f), Sense::Drag);
        if (pad.held && pad.pointer) {
            s = std::clamp((pad.pointer->x - pad.rect.min.x) / pad.rect.width(), 0.0f, 1.0f);
            v = 1.0f - std::clamp((pad.pointer->y - pad.rect.min.y) / pad.rect.height(), 0.0f, 1.0f);
        }
        const Color base = Color::from_hsv(hs.h, 1.0f, 1.0f);
        const Vec2 dot =
            pad.rect.min + vec2(s * pad.rect.width(), (1.0f - v) * pad.rect.height());
        const float lift = ui.ctx->animate_bool(pad.id, pad.held, Tuning::PRESS());
        const Material lens = ui.ctx->theme.lens;
        {
            Painter p = ui.painter();
            p.fill(pad.rect, 14.0f, base);
            p.gradient(pad.rect, 14.0f, Color::WHITE(), Color::white(0.0f), vec2(1.0f, 0.0f));
            p.gradient(pad.rect, 14.0f, Color::black(0.0f), Color::BLACK(), vec2(0.0f, 1.0f));
            const Rect d = Rect::from_center_size(dot, Vec2::splat(20.0f + 14.0f * lift));
            p.stroke(d, Corner::capsule(), 2.0f, Color::white(0.95f));
            p.glass(Glass::make(d, Corner::capsule(), lens));
        }

        const Response bar = ui.allocate_response(vec2(212.0f, 22.0f), Sense::Drag);
        if (bar.held && bar.pointer) {
            hs.h = std::clamp(
                (bar.pointer->x - bar.rect.min.x - 8.0f) / (bar.rect.width() - 16.0f), 0.0f,
                0.999f);
        }
        const float bar_lift = ui.ctx->animate_bool(bar.id, bar.held, Tuning::PRESS());
        {
            Painter p = ui.painter();
            const Rect track = bar.rect.shrink2(vec2(0.0f, 6.0f));
            constexpr int n = 6;
            const std::uint32_t tm =
                p.add_mask(track, Corner::capsule(), false, Feather{});
            p.with_mask(tm, [&](Painter& p) {
                for (int i = 0; i < n; ++i) {
                    const float w = track.width() / n;
                    const Rect seg = Rect::from_min_size(
                        track.min + vec2(w * static_cast<float>(i), 0.0f),
                        vec2(w + 0.5f, track.height()));
                    const Color a = Color::from_hsv(static_cast<float>(i) / n, 0.95f, 1.0f);
                    const Color b = Color::from_hsv(static_cast<float>(i + 1) / n, 0.95f, 1.0f);
                    p.gradient(seg, 0.0f, a, b, vec2(1.0f, 0.0f));
                }
            });
            const float x = bar.rect.min.x + 8.0f + hs.h * (bar.rect.width() - 16.0f);
            const Rect d = Rect::from_center_size(
                vec2(x, bar.rect.center().y), vec2(26.0f + 8.0f * bar_lift, 20.0f + 8.0f * bar_lift));
            p.glass(Glass::make(d, Corner::capsule(), lens));
        }
        if (pad.held || bar.held) {
            *color = Color::from_hsv(hs.h, s, v);
        }
        const std::string hex = hex_label(color->to_hex());
        ui.caption(hex);
    });
    hs.hex = color_->to_hex();
    ui.ctx->set(r.id, hs);
    r.changed = before != color_->to_hex();
    return r;
}

// --- Ui conveniences (from color_picker.rs) -------------------------------------

Response Ui::color_picker(Color* color) {
    ColorPicker p(color);
    return add(p);
}

}  // namespace fluido
