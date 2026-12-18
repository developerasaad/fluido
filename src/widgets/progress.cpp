// Port of widgets/progress.rs: progress bar, gauge and spinner.

#include <fluido/widgets/progress.hpp>

#include <algorithm>
#include <cmath>

namespace fluido {

namespace {

constexpr float TAU = 6.283185307179586476925286766559f;

}  // namespace

// --- ProgressBar (from progress.rs) ------------------------------------------

ProgressBar::ProgressBar(float value) : value_(value) {}

ProgressBar& ProgressBar::set_height(float height) {
    height_ = height;
    return *this;
}

ProgressBar& ProgressBar::set_tint(Color color) {
    tint_ = color;
    return *this;
}

ProgressBar& ProgressBar::set_track(Color color) {
    track_ = color;
    return *this;
}

Response ProgressBar::ui(Ui& ui) {
    const float w = [](float v) { return v < 60.0f ? 60.0f : (v > 460.0f ? 460.0f : v); }(
        ui.available_width());
    Response r = ui.allocate_response(vec2(w, height_), Sense::Hover);
    if (Node* n = ui.access(r.id, Role::ProgressIndicator, r.rect)) {
        n->set_numeric(
            std::clamp(value_, 0.0f, 1.0f), 0.0, 1.0, std::nullopt);
    }
    const float v =
        ui.ctx->animate(r.id, std::clamp(value_, 0.0f, 1.0f), Tuning::make(0.5f, 1.0f));
    const Color fill = tint_ ? *tint_ : ui.ctx->theme.accent;
    const Color track = track_ ? *track_ : ui.surface.strong_fill_color();
    Painter p = ui.painter();
    p.fill(r.rect, Corner::capsule(), track);
    if (v > 0.0005f) {
        // Below the height of the bar the fill shrinks into a dot rather
        // than squashing its round ends.
        const float fw = r.rect.width() * v;
        const float h = std::min(height_, std::max(fw, height_ * 0.5f));
        const Rect bar = Rect::from_min_size(
            vec2(r.rect.min.x, r.rect.center().y - h * 0.5f), vec2(std::max(fw, h), h));
        p.fill(bar, Corner::capsule(), fill);
    }
    return r;
}

// --- Gauge --------------------------------------------------------------------

Gauge::Gauge(float value, std::string_view label) : value_(value), label_(label) {}

Gauge& Gauge::set_size(float size) {
    size_ = size;
    return *this;
}

Gauge& Gauge::set_tint(Color color) {
    tint_ = color;
    return *this;
}

Gauge& Gauge::set_thickness(float thickness) {
    thickness_ = thickness;
    return *this;
}

Gauge& Gauge::set_label_size(float size) {
    label_size_ = size;
    return *this;
}

Gauge& Gauge::set_label_padding(float padding) {
    padding_ = padding;
    return *this;
}

Response Gauge::ui(Ui& ui) {
    Response r = ui.allocate_response(Vec2::splat(size_), Sense::Hover);
    if (Node* n = ui.access(r.id, Role::Meter, r.rect)) {
        n->set_label(std::string(label_))
            .set_numeric(std::clamp(value_, 0.0f, 1.0f), 0.0, 1.0, std::nullopt);
    }
    const float v =
        ui.ctx->animate(r.id, std::clamp(value_, 0.0f, 1.0f), Tuning::make(0.6f, 0.85f));
    const float radius = size_ * 0.5f;
    const float w = std::clamp(thickness_.value_or(size_ * 0.11f), 1.0f, radius * 0.6f);
    const float pad = std::max(padding_.value_or(size_ * 0.09f), 0.0f);
    const float room = std::max(radius - w - pad, 1.0f);
    // Lay out the label, shrinking until it fits in a circle of `room`.
    const auto fit = [&](float start) {
        std::shared_ptr<const TextLayout> l =
            ui.layout_text(label_, TextStyle::make(start).with_weight(Weight::Semibold));
        // Glyphs fill about three quarters of the line height.
        const Vec2 half = vec2(l->size.x, l->size.y * 0.74f) * 0.5f;
        const float k = room / std::max(half.length(), 0.01f);
        if (k >= 1.0f) {
            return l;
        }
        // Text scales with its size. Round down to half points so the
        // layout is not redone for every tiny change.
        const float fitted =
            std::max(std::floor(start * k * 2.0f) * 0.5f, MIN_GAUGE_LABEL);
        return ui.layout_text(label_, TextStyle::make(fitted).with_weight(Weight::Semibold));
    };
    auto l = fit(label_size_.value_or(size_ * 0.22f));
    const Color track = ui.surface.fill_color();
    const Color tc = ui.surface.text_color();
    const Vec2 center = r.rect.center();
    Painter p = ui.painter();
    p.arc(center, radius, w, 0.0f, TAU, track, track);
    if (v > 0.001f) {
        // The round caps stick out by half the width at both ends. Keep a
        // small gap between them when the ring is nearly full.
        const float cap = w / (radius - w * 0.5f);
        const float sweep = std::min(v * TAU, TAU - cap * 0.35f);
        p.arc(
            center, radius, w, -TAU / 4.0f, sweep, tint_.lerp(Color::WHITE(), 0.2f), tint_);
    }
    p.text_centered(r.rect, l, tc, 1.0f);
    return r;
}

// --- Spinner -------------------------------------------------------------------

Spinner::Spinner() = default;

Spinner& Spinner::set_size(float size) {
    size_ = size;
    return *this;
}

Response Spinner::ui(Ui& ui) {
    Response r = ui.allocate_response(Vec2::splat(size_), Sense::Hover);
    const float t = static_cast<float>(ui.ctx->time);
    const Color c = ui.surface.text_color();
    constexpr int n = 8;
    const float head = std::fmod(t * 1.1f, 1.0f) * n;
    Painter p = ui.painter();
    for (int i = 0; i < n; ++i) {
        const float a = static_cast<float>(i) / n * TAU - TAU / 4.0f;
        const Vec2 dir = vec2(std::cos(a), std::sin(a));
        const float age = std::fmod(head - static_cast<float>(i), static_cast<float>(n)) / n;
        const float k = size_ * 0.5f;
        p.line(
            r.rect.center() + dir * k * 0.46f,
            r.rect.center() + dir * k * 0.86f,
            size_ * 0.10f,
            c.alpha(0.12f + 0.62f * std::pow(1.0f - age, 1.8f)));
    }
    ui.ctx->request_repaint();
    return r;
}

// --- Ui conveniences (from progress.rs) -----------------------------------------

Response Ui::progress(float value) {
    ProgressBar b(value);
    return add(b);
}

Response Ui::spinner() {
    Spinner s;
    return add(s);
}

}  // namespace fluido
