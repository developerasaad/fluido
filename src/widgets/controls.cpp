#include <fluido/widgets/controls.hpp>

#include <algorithm>
#include <cmath>

namespace fluido {

namespace {

/// Glass well that fills with the accent color (checkbox.rs check_face).
void check_face(
    Ui& ui,
    const Response& r,
    const PressEffect& gel,
    const Rect& c,
    const Corner& corner,
    float t) {
    const Color accent = ui.ctx->theme.accent;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    if (ui.surface.is_glass()) {
        const Color f = ui.surface.strong_fill_color();
        ui.painter().fill(c, corner, f.lerp(accent, t));
        return;
    }
    Material m = ui.ctx->theme.regular;
    m.refraction = 8.0f;
    m.depth = 7.0f;
    m.shadow *= 0.8f;
    m.shadow_radius = 6.0f;
    m.shadow_y = 2.0f;
    m.dark_edge = 0.24f;
    m.tint = accent.alpha(0.92f * t);
    Glass g = Glass::make(c, corner, m);
    ui.ctx->prepare_glass(r.id, g, true);
    g.brightness = 0.02f * std::max(gel.amount, 0.0f);
    g.glow = gel.glow;
    ui.painter().glass(g);
}

}  // namespace

// --- Checkbox -----------------------------------------------------------------

Checkbox::Checkbox(bool& on, std::string_view label) : on_(&on), label_(label) {}

Response Checkbox::ui(Ui& ui) {
    const float b = 22.0f;
    const TextStyle st = TextStyle::make(ui.ctx->theme.body_size);
    auto l = ui.layout_text(label_, st);
    Response r = ui.allocate_response(vec2(b + 9.0f + l->size.x, 28.0f), Sense::Click);
    ui.ctx->focusable(r.id);
    if (r.clicked) {
        *on_ = !*on_;
        r.changed = true;
    }
    if (Node* n = ui.access(r.id, Role::CheckBox, r.rect)) {
        n->set_label(std::string(label_)).set_toggled(*on_);
    }
    if (r.hovered) {
        ui.ctx->cursor = Cursor::Pointer;
    }
    const PressEffect gel = PressEffect::update(*ui.ctx, r, 0.8f);
    const float t =
        ui.ctx->animate_bool(r.id.with("on"), *on_, Tuning::make(0.32f, 0.62f));
    const Rect c = Rect::from_center_size(
        vec2(r.rect.min.x + b * 0.5f, r.rect.center().y),
        Vec2::splat(b * (1.0f + 0.12f * gel.amount)));
    check_face(ui, r, gel, c, Corner::radius_of(7.0f), t);
    // Tick drawn stroke by stroke.
    const float k = std::clamp(t * 1.1f, 0.0f, 1.0f);
    const Vec2 p0 = c.center() + vec2(-5.0f, 0.4f);
    const Vec2 p1 = c.center() + vec2(-1.5f, 4.0f);
    const Vec2 p2 = c.center() + vec2(5.2f, -4.0f);
    const Color tc = ui.surface.text_color();
    Painter p = ui.painter();
    if (k > 0.02f) {
        const float a = std::min(k / 0.4f, 1.0f);
        const float b2 = std::clamp((k - 0.4f) / 0.6f, 0.0f, 1.0f);
        p.line(p0, p0.lerp(p1, a), 2.3f, Color::WHITE());
        if (b2 > 0.0f) {
            p.line(p1, p1.lerp(p2, b2), 2.3f, Color::WHITE());
        }
    }
    p.text(
        vec2(r.rect.min.x + b + 9.0f, r.rect.center().y - l->size.y * 0.5f), l, tc);
    ui.focus_ring(r.id, c, Corner::radius_of(7.0f));
    return r;
}

// --- Radio ----------------------------------------------------------------------

Radio::Radio(bool selected, std::string_view label)
    : selected_(selected), label_(label) {}

Response Radio::ui(Ui& ui) {
    const float b = 22.0f;
    const TextStyle st = TextStyle::make(ui.ctx->theme.body_size);
    auto l = ui.layout_text(label_, st);
    Response r = ui.allocate_response(vec2(b + 9.0f + l->size.x, 28.0f), Sense::Click);
    ui.ctx->focusable(r.id);
    if (Node* n = ui.access(r.id, Role::RadioButton, r.rect)) {
        n->set_label(std::string(label_)).set_toggled(selected_);
    }
    if (r.hovered) {
        ui.ctx->cursor = Cursor::Pointer;
    }
    const PressEffect gel = PressEffect::update(*ui.ctx, r, 0.8f);
    const float t =
        ui.ctx->animate_bool(r.id.with("on"), selected_, Tuning::make(0.34f, 0.55f));
    const Rect c = Rect::from_center_size(
        vec2(r.rect.min.x + b * 0.5f, r.rect.center().y),
        Vec2::splat(b * (1.0f + 0.12f * gel.amount)));
    check_face(ui, r, gel, c, Corner::capsule(), t);
    const Color tc = ui.surface.text_color();
    Painter p = ui.painter();
    const Rect dot = Rect::from_center_size(
        c.center(), Vec2::splat(std::max(8.5f * t, 0.0f)));
    p.fill(dot, Corner::circular(10.0f), Color::white(std::clamp(t, 0.0f, 1.0f)));
    p.text(
        vec2(r.rect.min.x + b + 9.0f, r.rect.center().y - l->size.y * 0.5f), l, tc);
    ui.focus_ring(r.id, c, Corner::capsule());
    return r;
}

// --- Image ---------------------------------------------------------------------

ImageWidget::ImageWidget(ImageId id, const Vec2& size) : id_(id), size_(size) {}

ImageWidget& ImageWidget::set_corner(const Corner& corner) {
    corner_ = corner;
    return *this;
}

Response ImageWidget::ui(Ui& ui) {
    Response r = ui.allocate_response(size_, Sense::Hover);
    ui.painter().image(r.rect, corner_, id_, rect(0.0f, 0.0f, 1.0f, 1.0f), Color::WHITE());
    return r;
}

// --- Toggle ----------------------------------------------------------------------

Toggle::Toggle(bool& on) : on_(&on) {}

Toggle& Toggle::set_label(std::string_view label) {
    label_ = label;
    return *this;
}

Toggle& Toggle::set_tint(Color color) {
    tint_ = color;
    return *this;
}

Toggle& Toggle::set_scale(float scale) {
    scale_ = scale;
    return *this;
}

Response Toggle::ui(Ui& ui) {
    const float k = scale_;
    const Vec2 size = vec2(60.0f, 27.0f) * k;
    const Vec2 rest = vec2(36.0f, 23.0f) * k;
    const Vec2 lifted = vec2(52.0f, 35.0f) * k;
    const TextStyle st = TextStyle::make(ui.ctx->theme.body_size);
    std::shared_ptr<const TextLayout> text;
    if (!label_.empty()) {
        text = ui.layout_text(label_, st);
    }
    const bool fill_row = text && !ui.is_horizontal();
    const float tw = text ? text->size.x + 12.0f : 0.0f;
    const float total = fill_row ? ui.available_width() : size.x + tw;
    const Rect rect = ui.allocate(vec2(total, size.y + 4.0f));
    const Id id = ui.next_id();
    const Rect track = Rect::from_min_size(
        vec2(rect.max.x - size.x, rect.center().y - size.y * 0.5f), size)
        .snap(ui.ctx->pixels_per_point);
    Response r = ui.interact(id, rect, Sense::Drag);
    ui.ctx->focusable(id);
    if (r.hovered) {
        ui.ctx->cursor = Cursor::Pointer;
    }
    const float pad = 2.0f * k;
    const float ox = track.min.x;
    const float x0 = pad + rest.x * 0.5f;
    const float x1 = track.width() - pad - rest.x * 0.5f;
    Thumb d = load_thumb(*ui.ctx, id);
    const bool before = *on_;
    const std::optional<float> dragged =
        drag_target(*ui.ctx, id, r, ox, d.pos.value, x0, x1, 5.0f * k);
    const float mid = (x0 + x1) * 0.5f;
    if (r.released) {
        const bool moved =
            r.pointer && std::abs(r.pointer->x - ui.ctx->input.press_origin.x) > 4.0f;
        *on_ = moved ? d.pos.value > mid : !before;
    }
    if ((r.focused
         && (ui.ctx->input.take_key(Key::Space()) || ui.ctx->input.take_key(Key::Enter())))
        || ui.ctx->access_requested(id, Action::click())) {
        *on_ = !*on_;
    }
    if (Node* n = ui.access(id, Role::Switch, rect)) {
        n->set_label(std::string(label_)).set_toggled(*on_);
    }
    r.changed = before != *on_;
    const float home = *on_ ? x1 : x0;
    // Without a drag a press only lifts the thumb where it is.
    const bool moved =
        r.pointer && std::abs(r.pointer->x - ui.ctx->input.press_origin.x) > 3.0f;
    const float target = (dragged && moved) ? *dragged : home;
    if (r.changed && d.lift.value < 0.3f) {
        d.lift.value = 0.31f;
    }
    const Tuning follow = (dragged && moved) ? Tuning::make(0.14f, 0.9f)
                                             : Tuning::make(0.32f, 0.80f);
    const ThumbFrame f = d.step(*ui.ctx, target, follow, r.held, rest, lifted);
    store_thumb(*ui.ctx, id, d);

    const float t = std::clamp((d.pos.value - x0) / (x1 - x0), 0.0f, 1.0f);
    const Color off = ui.surface.strong_fill_color();
    const Color knob = ui.surface.thumb_color();
    const Rect thumb = thumb_rect(*ui.ctx, vec2(ox + d.pos.value, track.center().y), f);
    const Glass glass = thumb_glass(*ui.ctx, thumb, f, knob, k);
    const Color tc = ui.surface.text_color();
    const Color on_c = tint_;
    Painter p = ui.painter();
    if (text) {
        p.text(vec2(rect.min.x, rect.center().y - text->size.y * 0.5f), text, tc);
    }
    p.fill(track, Corner::capsule(), off);
    p.fill(track, Corner::capsule(), on_c.fade(t));
    p.glass(glass);
    ui.focus_ring(id, track, Corner::capsule());
    return r;
}

// --- Ui conveniences (from checkbox.rs, toggle.rs, image.rs) --------------------

Response Ui::checkbox(bool* on, std::string_view label) {
    Checkbox c(*on, label);
    return add(c);
}

Response Ui::toggle(bool* on, std::string_view label) {
    Toggle t(*on);
    t.set_label(label);
    return add(t);
}

Response Ui::image(ImageId id, const Vec2& size, const Corner& corner) {
    ImageWidget w(id, size);
    w.set_corner(corner);
    return add(w);
}

}  // namespace fluido
