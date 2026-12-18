// Port of widgets/progress.rs: progress bar, gauge and spinner, and
// widgets/collapsing.rs: collapsing sections.

#include <fluido/widgets/panel.hpp>

#include <algorithm>
#include <cmath>

namespace fluido {

namespace {

constexpr float TAU = 6.283185307179586476925286766559f;

}  // namespace

// --- ProgressBar (from progress.rs) ------------------------------------------

class ProgressBar : public Widget {
  public:
    /// Creates a bar filled to `value`, from 0 to 1.
    explicit ProgressBar(float value);

    /// Sets the height in points. The default is 6.
    ProgressBar& set_height(float height);
    /// Sets the fill color. The default is the theme accent.
    ProgressBar& set_tint(Color color);
    /// Sets the color of the unfilled track. The default is the strong
    /// fill of the surface below.
    ProgressBar& set_track(Color color);

    Response ui(Ui& ui) override;

  private:
    float value_;
    float height_ = 6.0f;
    std::optional<Color> tint_;
    std::optional<Color> track_;
};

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

class Gauge : public Widget {
  public:
    /// Creates a ring filled to `value`, from 0 to 1.
    Gauge(float value, std::string_view label);

    /// Sets the diameter in points. The default is 64.
    Gauge& set_size(float size);
    /// Sets the fill color. The default is green.
    Gauge& set_tint(Color color);
    /// Sets the width of the ring in points. The default is 11 percent of
    /// the diameter.
    Gauge& set_thickness(float thickness);
    /// Sets the largest font size of the label in points. The default is
    /// 22 percent of the diameter. Labels that do not fit are drawn
    /// smaller.
    Gauge& set_label_size(float size);
    /// Sets the space kept between the label and the inside of the ring, in
    /// points. The default is 9 percent of the diameter.
    Gauge& set_label_padding(float padding);

    Response ui(Ui& ui) override;

  private:
    float value_;
    float size_ = 64.0f;
    std::string_view label_;
    Color tint_ = Color::GREEN();
    std::optional<float> thickness_;
    std::optional<float> label_size_;
    std::optional<float> padding_;
};

/// Smallest label size a gauge shrinks to, in points.
inline constexpr float MIN_GAUGE_LABEL = 7.0f;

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

class Spinner : public Widget {
  public:
    /// Creates a spinner 24 points wide.
    Spinner();
    /// Sets the diameter in points.
    Spinner& set_size(float size);

    Response ui(Ui& ui) override;

  private:
    float size_ = 24.0f;
};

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

// --- Collapsing ----------------------------------------------------------------

/// A title that shows or hides the content below it when clicked.
class Collapsing {
  public:
    /// Creates a closed section.
    explicit Collapsing(std::string_view title);
    /// Sets whether the section starts open. Only the first frame counts.
    Collapsing& default_open(bool open);

    /// Shows the title, and the content drawn by `f` while open.
    template <typename F>
    void show(Ui& ui, F&& f) {
        const Id id = ui.make_id("collapsing", std::string(title_));
        struct State {
            bool open = false;
            float h = 0.0f;
        };
        State s = ui.ctx->try_get<State>(id).value_or(State{default_open_, 0.0f});
        const float w = ui.available_width();
        const Rect rect = ui.allocate(vec2(w, 30.0f));
        const Response r = ui.interact(id, rect, Sense::Click);
        ui.ctx->focusable(id);
        if (r.clicked) {
            s.open = !s.open;
        }
        if (Node* n = ui.access(id, Role::Button, rect)) {
            n->set_label(std::string(title_)).set_expanded(s.open);
        }
        if (r.hovered) {
            ui.ctx->cursor = Cursor::Pointer;
        }
        const float t =
            ui.ctx->animate_bool(id.with("t"), s.open, Tuning::make(0.40f, 0.84f));
        const TextStyle st =
            TextStyle::make(ui.ctx->theme.body_size).with_weight(Weight::Semibold);
        auto l = ui.layout_text(title_, st);
        const Color c = ui.surface.text_color();
        const Color cc = ui.surface.secondary_color();
        const Vec2 m = vec2(rect.min.x + 8.0f, rect.center().y);
        const float a = t * TAU / 4.0f;
        const auto rot = [a](const Vec2& v) {
            return vec2(
                v.x * std::cos(a) - v.y * std::sin(a),
                v.x * std::sin(a) + v.y * std::cos(a));
        };
        Painter p = ui.painter();
        p.line(m + rot(vec2(-2.4f, -5.0f)), m + rot(vec2(2.8f, 0.0f)), 2.1f, cc);
        p.line(m + rot(vec2(2.8f, 0.0f)), m + rot(vec2(-2.4f, 5.0f)), 2.1f, cc);
        p.text(vec2(rect.min.x + 22.0f, rect.center().y - l->size.y * 0.5f), l, c);
        ui.focus_ring(id, rect, Corner::radius_of(8.0f));

        if (t > 0.002f || s.h == 0.0f) {
            const float shown = s.h * std::max(t, 0.0f);
            const Rect body = Rect::from_min_size(
                vec2(rect.min.x + 22.0f, rect.max.y + 4.0f), vec2(w - 22.0f, 10000.0f));
            const Rect old_clip = ui.clip;
            const float old_op = ui.opacity;
            ui.clip = ui.clip.intersect(Rect{
                vec2(-1e6f, rect.max.y),
                vec2(
                    1e6f,
                    rect.max.y + 4.0f + shown + (t > 0.98f ? 40.0f : 0.0f))});
            ui.opacity *= std::clamp((t - 0.15f) / 0.85f, 0.0f, 1.0f);
            auto [used_size, r2] = ui.in_rect_sized("body", body, std::forward<F>(f));
            (void)r2;
            ui.clip = old_clip;
            ui.opacity = old_op;
            if (s.h == 0.0f) {
                ui.ctx->request_relayout();
            }
            s.h = used_size.y + 4.0f;
            // Exactly the revealed height, without a spacing of its own, so
            // the section shrinks all the way to the title instead of
            // stopping one spacing short and then jumping.
            ui.space(shown);
        }
        ui.ctx->set(id, s);
    }

  private:
    std::string_view title_;
    bool default_open_ = false;
};

}  // namespace fluido
