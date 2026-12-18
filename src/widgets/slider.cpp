#include <fluido/widgets/slider.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

namespace fluido {

namespace {

constexpr float FLOAT_MIN = -std::numeric_limits<float>::max();
constexpr float FLOAT_MAX = std::numeric_limits<float>::max();

float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

}  // namespace

// --- Slider ---------------------------------------------------------------------

Slider::Slider(float* value, float lo, float hi)
    : value_(value), lo_(lo), hi_(hi) {}

Slider& Slider::set_step(float s) {
    step_ = s;
    return *this;
}

Slider& Slider::set_width(float width) {
    width_ = width;
    return *this;
}

Slider& Slider::set_scale(float s) {
    scale_ = s;
    return *this;
}

Slider& Slider::set_tint(Color color) {
    tint_ = color;
    return *this;
}

Slider& Slider::set_thumb_color(Color color) {
    knob_ = color;
    return *this;
}

Slider& Slider::set_track_color(Color color) {
    track_ = color;
    return *this;
}

Response Slider::ui(Ui& ui) {
    const float k = scale_;
    const Vec2 rest = vec2(37.0f, 24.0f) * k;
    const Vec2 lifted = vec2(50.4f, 34.6f) * k;
    const float track_h = 7.2f * k;
    const float w = width_ ? *width_
                           : std::clamp(ui.available_width(), 80.0f, 420.0f);
    const float h = std::max(rest.y + 8.0f * k, std::min(ui.ctx->theme.control_height, 32.0f));
    Response r = ui.allocate_response(vec2(w, h), Sense::Drag);
    ui.ctx->focusable(r.id);
    const float lo = lo_;
    const float hi = hi_;
    const float span = std::max(hi - lo, 1e-6f);
    Thumb d = load_thumb(*ui.ctx, r.id);
    // The thumb travels inside the track. All x values are relative to it.
    const float ox = r.rect.min.x;
    const float x0 = rest.x * 0.5f;
    const float x1 = r.rect.width() - rest.x * 0.5f;
    const auto to_x = [&](float v) {
        return x0 + (x1 - x0) * clampf((v - lo) / span, 0.0f, 1.0f);
    };

    // Grabbing the thumb keeps the offset to the pointer.
    struct Grab {
        float off = 0.0f;
    };
    Grab grab = ui.ctx->get<Grab>(r.id);
    float over = 0.0f;
    const float before = *value_;
    if (r.pointer && r.held) {
        if (r.pressed) {
            const float at = d.pos.value + ox;
            grab = Grab{std::abs(r.pointer->x - at) < lifted.x * 0.6f ? r.pointer->x - at : 0.0f};
        }
        const float x = r.pointer->x - ox - grab.off;
        over = rubber_band(x - clampf(x, x0, x1), 10.0f * k);
        float v = lo + span * clampf((x - x0) / std::max(x1 - x0, 1.0f), 0.0f, 1.0f);
        if (step_) {
            v = clampf(lo + std::round((v - lo) / *step_) * *step_, lo, hi);
        }
        *value_ = v;
    }
    ui.ctx->set(r.id, grab);
    if (r.focused) {
        const float s = step_ ? *step_ : span / 40.0f;
        if (ui.ctx->input.take_key(Key::Right()) || ui.ctx->input.take_key(Key::Up())) {
            *value_ = std::min(*value_ + s, hi);
        }
        if (ui.ctx->input.take_key(Key::Left()) || ui.ctx->input.take_key(Key::Down())) {
            *value_ = std::max(*value_ - s, lo);
        }
    }
    if (const auto v = ui.ctx->take_access_number(r.id)) {
        *value_ = clampf(static_cast<float>(*v), lo, hi);
    }
    if (Node* n = ui.access(r.id, Role::Slider, r.rect)) {
        n->set_numeric(*value_, lo, hi, step_ ? std::optional<double>(*step_) : std::nullopt);
    }
    r.changed = before != *value_;
    if (r.hovered || r.held) {
        ui.ctx->cursor = Cursor::Grab;
    }

    const float target = to_x(*value_) + over;
    // Tight under the finger, loose while catching up after a press
    // elsewhere.
    const float gap = std::abs(d.pos.value - target) / lifted.x;
    const Tuning follow = (r.held && !step_)
        ? Tuning::make(0.085f + 0.16f * smoothstep(0.4f, 1.6f, gap), 0.92f)
        : Tuning::make(0.30f, 0.82f);
    const ThumbFrame f = d.step(*ui.ctx, target, follow, r.held, rest, lifted);
    store_thumb(*ui.ctx, r.id, d);
    const float px = ox + d.pos.value;

    const float cy = r.rect.center().y;
    const Color accent = tint_ ? *tint_ : ui.ctx->theme.accent;
    const Color track_c = track_ ? *track_ : ui.surface.strong_fill_color();
    const Color knob = knob_ ? *knob_ : ui.surface.thumb_color();
    const Rect track = Rect::from_center_size(r.rect.center(), vec2(w, track_h));
    const Rect thumb = thumb_rect(*ui.ctx, vec2(px, cy), f);
    const Glass glass = thumb_glass(*ui.ctx, thumb, f, knob, k);
    Painter p = ui.painter();
    p.fill(track, Corner::circular(track_h), track_c);
    const Rect fill{track.min, vec2(std::max(px, track.min.x + track_h), track.max.y)};
    p.fill(fill, Corner::circular(track_h), accent);
    if (step_) {
        const int n = static_cast<int>(std::round(span / *step_));
        if (n >= 1 && n <= 12) {
            for (int i = 0; i <= n; ++i) {
                const float x = ox + to_x(lo + *step_ * static_cast<float>(i));
                p.fill(
                    Rect::from_center_size(vec2(x, cy), vec2(2.0f, 2.0f) * k),
                    Corner::circular(1.0f * k), Color::black(0.16f));
            }
        }
    }
    p.glass(glass);
    ui.focus_ring(r.id, thumb, Corner::capsule());
    return r;
}

// --- DragValue --------------------------------------------------------------------

DragValue::DragValue(float* value) : value_(value) {}

DragValue& DragValue::set_speed(float speed) {
    speed_ = speed;
    return *this;
}

DragValue& DragValue::set_range(float lo, float hi) {
    lo_ = lo;
    hi_ = hi;
    return *this;
}

DragValue& DragValue::set_decimals(int decimals) {
    decimals_ = decimals;
    return *this;
}

DragValue& DragValue::set_suffix(std::string_view suffix) {
    suffix_ = suffix;
    return *this;
}

Response DragValue::ui(Ui& ui) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f%s", decimals_, *value_, std::string(suffix_).c_str());
    const std::string text(buffer);
    const TextStyle st = TextStyle::make(ui.ctx->theme.body_size).with_weight(Weight::Medium);
    auto l = ui.layout_text(text, st);
    Response r =
        ui.allocate_response(vec2(std::max(l->size.x + 26.0f, 64.0f), 30.0f), Sense::Drag);
    ui.ctx->focusable(r.id);
    if (r.hovered || r.held) {
        ui.ctx->cursor = Cursor::ResizeHorizontal;
    }
    const float lo = lo_;
    const float hi = hi_;
    const float before = *value_;
    if (r.held) {
        *value_ = clampf(*value_ + r.delta.x * speed_, lo, hi);
    }
    if (r.focused) {
        const int d = (ui.ctx->input.key(Key::Right()) ? 1 : 0)
                    - (ui.ctx->input.key(Key::Left()) ? 1 : 0);
        *value_ = clampf(*value_ + static_cast<float>(d) * speed_, lo, hi);
    }
    if (const auto v = ui.ctx->take_access_number(r.id)) {
        *value_ = clampf(static_cast<float>(*v), lo, hi);
    }
    if (Node* n = ui.access(r.id, Role::SpinButton, r.rect)) {
        n->set_numeric(*value_, lo, hi, speed_).set_value(text);
    }
    r.changed = before != *value_;
    const PressEffect gel = PressEffect::update(*ui.ctx, r, 0.6f);
    const Color c = ui.surface.fill_color();
    const Color t = ui.surface.text_color();
    Painter p = ui.painter();
    p.fill(gel.rect, Corner::radius_of(9.0f), c.fade(1.0f + gel.hover * 0.6f));
    p.text_centered(gel.rect, l, t, gel.scale);
    ui.focus_ring(r.id, gel.rect, Corner::radius_of(9.0f));
    return r;
}

// --- Stepper ----------------------------------------------------------------------

Stepper::Stepper(int* value, int lo, int hi) : value_(value), lo_(lo), hi_(hi) {}

Response Stepper::ui(Ui& ui) {
    const Vec2 size = vec2(92.0f, 32.0f);
    const Rect rect = ui.allocate(size);
    const Id id = ui.next_id();
    Response res = ui.interact(id, rect, Sense::Hover);
    const float mid = rect.center().x;
    const Rect l{rect.min, vec2(mid, rect.max.y)};
    const Rect rr{vec2(mid, rect.min.y), rect.max};
    const Response a = ui.interact(id.with(0u), l, Sense::Click);
    const Response b = ui.interact(id.with(1u), rr, Sense::Click);
    const int before = *value_;
    if (a.clicked || ui.ctx->access_requested(id, Action::decrement())) {
        *value_ -= 1;
    }
    if (b.clicked || ui.ctx->access_requested(id, Action::increment())) {
        *value_ += 1;
    }
    if (const auto v = ui.ctx->take_access_number(id)) {
        *value_ = static_cast<int>(std::llround(*v));
    }
    *value_ = std::clamp(*value_, lo_, hi_);
    if (Node* n = ui.access(id, Role::SpinButton, rect)) {
        n->set_numeric(*value_, lo_, hi_, 1.0);
    }
    if (Node* n = ui.access(a.id, Role::Button, l)) {
        n->set_label("Decrease");
    }
    if (Node* n = ui.access(b.id, Role::Button, rr)) {
        n->set_label("Increase");
    }
    res.changed = before != *value_;
    const PressEffect ga = PressEffect::update(*ui.ctx, a, 1.0f);
    const PressEffect gb = PressEffect::update(*ui.ctx, b, 1.0f);
    Rect bar = rect;
    for (const PressEffect* g : {&ga, &gb}) {
        if (std::abs(g->amount) > 0.001f) {
            bar = bar.union_with(g->rect);
        }
    }
    const auto can = std::make_pair(*value_ > lo_, *value_ < hi_);
    Color color = ui.surface.text_color();
    if (ui.surface.is_glass()) {
        const Color c = ui.surface.fill_color();
        ui.painter().fill(bar, Corner::capsule(), c);
    } else {
        const Material m = ui.ctx->theme.regular;
        Glass g = Glass::make(bar, Corner::capsule(), m);
        color = ui.ctx->prepare_glass(id, g, true).surface().text_color();
        g.brightness = 0.02f * std::max(std::max(ga.amount, gb.amount), 0.0f);
        g.glow = [&]() -> std::optional<std::pair<Vec2, float>> {
            std::optional<std::pair<Vec2, float>> best;
            if (ga.glow && (!best || ga.glow->second > best->second)) best = ga.glow;
            if (gb.glow && (!best || gb.glow->second > best->second)) best = gb.glow;
            return best;
        }();
        ui.painter().glass(g);
    }
    const Color sep = color.alpha(0.16f);
    Painter p = ui.painter();
    p.icon(
        ga.rect.center(), 16.0f * ga.scale, Icon::Minus,
        color.fade(can.first ? 1.0f : 0.3f));
    p.icon(
        gb.rect.center(), 16.0f * gb.scale, Icon::Plus,
        color.fade(can.second ? 1.0f : 0.3f));
    p.line(vec2(mid, rect.min.y + 8.0f), vec2(mid, rect.max.y - 8.0f), 1.0f, sep);
    return res;
}

// --- Segmented ----------------------------------------------------------------------

Segmented::Segmented(std::size_t* selected, const std::vector<std::string_view>& labels)
    : selected_(selected), labels_(&labels) {}

Segmented& Segmented::set_width(float width) {
    width_ = width;
    return *this;
}

Segmented& Segmented::set_scale(float scale) {
    scale_ = scale;
    return *this;
}

Segmented& Segmented::set_thumb_color(Color color) {
    knob_ = color;
    return *this;
}

Segmented& Segmented::set_track_color(Color color) {
    track_ = color;
    return *this;
}

Segmented& Segmented::fit() {
    fit_ = true;
    return *this;
}

Response Segmented::ui(Ui& ui) {
    const float k = scale_;
    const float h = 34.0f * k;
    const float font = 12.8f * k;
    const std::size_t n = std::max<std::size_t>(labels_->size(), 1);
    const TextStyle quiet = TextStyle::make(font).with_weight(Weight::Medium);
    const TextStyle loud = TextStyle::make(font).with_weight(Weight::Semibold);
    std::vector<std::pair<std::shared_ptr<const TextLayout>, std::shared_ptr<const TextLayout>>> texts;
    texts.reserve(labels_->size());
    for (const std::string_view label : *labels_) {
        texts.emplace_back(ui.layout_text(label, quiet), ui.layout_text(label, loud));
    }
    std::vector<float> natural;
    natural.reserve(texts.size());
    for (const auto& [q, l] : texts) {
        natural.push_back(l->size.x + 36.0f * k);
    }
    float total = 0.0f;
    if (fit_) {
        for (const float v : natural) total += v;
    } else {
        for (const float v : natural) total = std::max(total, v);
        total *= static_cast<float>(n);
    }
    const float w = std::min(width_ ? *width_ : total, std::max(ui.available_width(), 60.0f));
    std::vector<float> widths;
    if (fit_) {
        widths.reserve(natural.size());
        for (const float v : natural) widths.push_back(v * w / total);
    } else {
        widths.assign(n, w / static_cast<float>(n));
    }
    if (widths.empty()) {
        widths.push_back(w);
    }
    Response r = ui.allocate_response(vec2(w, h), Sense::Drag);
    ui.ctx->focusable(r.id);
    const Rect rect = r.rect;
    float x = rect.min.x;
    std::vector<Rect> cells;
    cells.reserve(widths.size());
    for (const float cw : widths) {
        cells.push_back(Rect::from_min_size(vec2(x, rect.min.y), vec2(cw, h)));
        x += cw;
    }

    const std::size_t before = *selected_;
    *selected_ = std::min(before, n - 1);
    Thumb d = load_thumb(*ui.ctx, r.id);
    const float ox = rect.min.x;
    const float first = cells[0].center().x - ox;
    const float last = cells[n - 1].center().x - ox;
    const std::optional<float> dragged =
        drag_target(*ui.ctx, r.id, r, ox, d.pos.value, first, last, 8.0f * k);
    const auto nearest = [&](float px) -> std::size_t {
        std::size_t best = 0;
        float best_d = std::numeric_limits<float>::max();
        for (std::size_t i = 0; i < n; ++i) {
            const float d2 = std::abs(cells[i].center().x - ox - px);
            if (d2 < best_d) {
                best_d = d2;
                best = i;
            }
        }
        return best;
    };
    if (r.released) {
        const float p = r.pointer ? r.pointer->x : d.pos.value + ox;
        const bool moved = std::abs(p - ui.ctx->input.press_origin.x) > 4.0f;
        if (moved) {
            *selected_ = nearest(d.pos.value);
        } else {
            std::optional<std::size_t> hit;
            for (std::size_t i = 0; i < cells.size(); ++i) {
                if (p >= cells[i].min.x && p < cells[i].max.x) {
                    hit = i;
                    break;
                }
            }
            *selected_ = hit ? *hit : nearest(p - ox);
        }
    }
    if (r.focused) {
        if (ui.ctx->input.take_key(Key::Right())) {
            *selected_ = std::min(*selected_ + 1, n - 1);
        }
        if (ui.ctx->input.take_key(Key::Left())) {
            *selected_ = *selected_ > 0 ? *selected_ - 1 : 0;
        }
    }
    if (r.hovered) {
        ui.ctx->cursor = Cursor::Pointer;
    }
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const Id sid = r.id.with("segment", static_cast<std::uint64_t>(i));
        if (ui.ctx->access_requested(sid, Action::click())) {
            *selected_ = i;
        }
        const bool sel = *selected_ == i;
        if (Node* node = ui.access(sid, Role::Tab, cells[i])) {
            node->set_label(std::string(i < labels_->size() ? (*labels_)[i] : ""))
                .set_selected(sel);
        }
    }
    r.changed = before != *selected_;

    const std::size_t sel = *selected_;
    const float target = dragged ? *dragged : cells[sel].center().x - ox;
    // Interpolate the resting width while travelling between cells.
    const std::size_t hover_cell = nearest(target);
    const float cell_w = ui.ctx->animate(r.id.with("w"), cells[hover_cell].width(), Tuning::SMOOTH());
    // The thumb sits half a point inside the track, rounded to whole
    // pixels so the snapped thumb has the same gap above and below.
    const float ppp = ui.ctx->pixels_per_point;
    const float inset = std::max(std::round(0.5f * k * ppp), 1.0f) / ppp;
    const Vec2 rest = vec2(cell_w, h - 2.0f * inset);
    const Vec2 lifted = vec2(cell_w * 1.07f + 4.0f * k, h * 1.34f);
    const Tuning follow = (dragged && !r.pressed) ? Tuning::make(0.13f, 0.9f)
                                                  : Tuning::make(0.36f, 0.80f);
    if (r.changed && d.lift.value < 0.3f) {
        // A tap: hop into the lens for the trip.
        d.lift.value = 0.31f;
    }
    const ThumbFrame f = d.step(*ui.ctx, target, follow, r.held, rest, lifted);
    store_thumb(*ui.ctx, r.id, d);

    const Rect thumb = thumb_rect(*ui.ctx, vec2(ox + d.pos.value, rect.center().y), f);
    const float lift = std::clamp(f.lift, 0.0f, 1.0f);
    const Color knob = knob_ ? *knob_
        : (ui.surface.darkness() > 0.5f ? Color::gray(0.42f) : Color::WHITE());
    const Color track_c = track_ ? *track_ : ui.surface.fill_color();
    const Color text_c = Color::BLACK().lerp(Color::WHITE(), ui.surface.darkness());
    const Color quiet_c = ui.surface.secondary_color().fade(0.78f);
    // The face is painted as a separate platter below the labels, so the
    // labels stay sharp on top of it and both bend in the lens.
    Glass glass = thumb_glass(*ui.ctx, thumb, f, knob, k);
    glass.material.tint = std::nullopt;
    glass.material.blur = 0.0f;
    glass.material.refraction *= 0.72f;
    glass.material.depth *= 0.55f;
    glass.material.dispersion *= 0.06f;
    glass.material.dark_edge *= 0.10f;
    glass.material.inner_glow *= 1.9f;
    glass.material.shadow *= 0.48f;
    glass.material.shadow_radius *= 1.0f + 0.7f * lift;
    glass.material.shadow_y *= 1.0f + 0.9f * lift;
    glass.material.shadow_tint *= 0.3f;
    glass.material.saturation = 1.0f;
    glass.material.light_range.first = 0.0f;
    glass.material.dark_range.first = 0.0f;
    const float grow = 1.0f + 0.15f * lift;
    // How much of the platter stays under the lifted lens.
    const float clear = fluido::lerp(0.68f, 0.92f, ui.ctx->theme.tint_above_default());

    Painter p = ui.painter();
    p.fill(rect, Corner::capsule(), track_c);
    const std::uint32_t outside = p.add_mask(thumb, Corner::capsule(), true, Feather{});
    p.with_mask(outside, [&](Painter& mp) {
        for (std::size_t i = 0; i < cells.size(); ++i) {
            mp.text_centered(cells[i], texts[i].first, quiet_c, 1.0f);
        }
    });
    p.fill(thumb, Corner::capsule(), knob.fade(fluido::lerp(1.0f, clear, lift)));
    const std::uint32_t inside = p.add_mask(thumb, Corner::capsule(), false, Feather{});
    p.with_mask(inside, [&](Painter& mp) {
        for (std::size_t i = 0; i < cells.size(); ++i) {
            mp.text_centered(cells[i], texts[i].second, text_c, grow);
        }
    });
    p.glass(glass);
    ui.focus_ring(r.id, rect, Corner::capsule());
    return r;
}

// --- Ui conveniences (from slider.rs, segmented.rs) -----------------------------

Response Ui::slider(float* value, float lo, float hi) {
    Slider s(value, lo, hi);
    return add(s);
}

Response Ui::segmented(std::size_t* selected, const std::vector<std::string_view>& labels) {
    Segmented s(selected, labels);
    return add(s);
}

}  // namespace fluido
