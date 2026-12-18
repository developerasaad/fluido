// Port of widgets/collapsing.rs: collapsible sections.

#pragma once

#include <fluido/accessibility.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/ui.hpp>

#include <cmath>
#include <string_view>
#include <utility>

namespace fluido {

/// A title that shows or hides the content below it when clicked.
class Collapsing {
  public:
    /// Creates a closed section.
    explicit Collapsing(std::string_view title)
        : title_(title) {}
    /// Sets whether the section starts open. Only the first frame counts.
    Collapsing& default_open(bool open) {
        default_open_ = open;
        return *this;
    }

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
        constexpr float TAU = 6.283185307179586476925286766559f;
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
            const auto sized = ui.in_rect_sized("body", body, std::forward<F>(f));
            const Vec2 used_size = sized.second;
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

/// Adds a closed section whose content `f` shows when the title is clicked.
template <typename F>
void collapsing(Ui& ui, std::string_view title, F&& f) {
    Collapsing(title).show(ui, std::forward<F>(f));
}

}  // namespace fluido
