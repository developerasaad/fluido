// Port of widgets/scroll.rs: scroll areas with smooth wheel steps, elastic
// ends and overlay scroll bars, and long lists that lay out only the visible
// rows.

#pragma once

#include <fluido/animation.hpp>
#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/material.hpp>
#include <fluido/paint.hpp>
#include <fluido/theme.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/press.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <utility>

namespace fluido {
namespace detail {

/// One scroll axis: offset, target, content size and bar grab point.
struct ScrollAxis {
    Spring offset;
    float target = 0.0f;
    float content = 0.0f;
    float grab = 0.0f;
};

/// State of a scroll area.
struct ScrollState {
    std::array<ScrollAxis, 2> axes;
    Spring bar;
    double last_move = 0.0;
};

}  // namespace detail

/// Scrolling with smooth wheel steps, elastic ends and overlay scroll bars.
/// Vertical by default; `horizontal` lays the content out in a row and
/// `both` scrolls on two axes. `fade` dissolves content at the edges, which
/// keeps floating glass legible without a solid bar behind it.
///
/// Long lists draw only what is visible with `show_rows`.
class ScrollArea {
  public:
    /// Vertical scrolling.
    ScrollArea() = default;

    /// Horizontal scrolling. Children are placed side by side and centered
    /// on the height of the area. Vertical wheel movement passes to the area
    /// around it; shift with the wheel or a sideways swipe scrolls this one.
    static ScrollArea horizontal() {
        ScrollArea s;
        s.x_ = true;
        s.y_ = false;
        return s;
    }
    /// Scrolling on both axes, for content larger than the view both ways.
    /// Children are stacked vertically in a column `content_width` wide, or
    /// as wide as they need when that is not set.
    static ScrollArea both() {
        ScrollArea s;
        s.x_ = true;
        return s;
    }

    /// Names the area. Needed when one `Ui` holds more than one scroll area.
    ScrollArea& set_id(std::string_view id) {
        id_ = id;
        return *this;
    }
    /// Sets the height. The default is the height left in the layout.
    ScrollArea& set_height(float height) {
        height_ = height;
        return *this;
    }
    /// Sets the width. The default is the width left in the layout.
    ScrollArea& set_width(float width) {
        width_ = width;
        return *this;
    }
    /// Width of the column the content is laid out in. A vertical area
    /// centers a narrower column and keeps the scroll bar at its own edge, so
    /// a readable column in a wide window still scrolls from the window edge.
    /// For `both` it is the width of the content.
    ScrollArea& set_content_width(float w) {
        content_width_ = w;
        return *this;
    }
    /// Distance of the scroll bars from the edges of the area, in points.
    /// The default is 4.
    ScrollArea& set_bar_inset(float inset) {
        bar_inset_ = std::max(inset, 0.0f);
        return *this;
    }
    /// Dissolve content over this distance at the top and bottom.
    ScrollArea& set_fade(float top, float bottom) {
        fade_.top = top;
        fade_.bottom = bottom;
        return *this;
    }
    /// Dissolve content over this distance at the left and right.
    ScrollArea& set_fade_sides(float left, float right) {
        fade_.left = left;
        fade_.right = right;
        return *this;
    }
    /// Space kept free for floating bars. Content scrolls below them.
    ScrollArea& set_insets(float top, float bottom) {
        inset_top_ = top;
        inset_bottom_ = bottom;
        return *this;
    }

    /// Shows the area with the content drawn by `f`.
    template <typename F>
    auto show(Ui& ui, F&& f) -> decltype(f(ui)) {
        return show_inner(ui, [&](Ui& sub, const Rect&) -> decltype(f(ui)) { return f(sub); });
    }

    /// A vertical list of `count` rows, each `row_height` tall, of which only
    /// the visible ones are laid out. `f` gets the range of rows to draw and
    /// must give each row exactly `row_height`.
    template <typename F>
    auto show_rows(Ui& ui, float row_height, std::size_t count, F&& f) {
        using RowRange = std::pair<std::size_t, std::size_t>;
        const float inset = inset_top_;
        return show_inner(ui, [&](Ui& sub, const Rect& visible) {
            const float stride = row_height + sub.spacing;
            const float top = std::max(visible.min.y - inset, 0.0f);
            const std::size_t first =
                std::min(static_cast<std::size_t>(std::floor(top / stride)), count);
            const std::size_t n =
                static_cast<std::size_t>(std::ceil(visible.height() / stride)) + 2;
            const std::size_t last = std::min(first + n, count);
            sub.space(static_cast<float>(first) * stride);
            const float total =
                std::max(static_cast<float>(count) * stride - sub.spacing, 0.0f);
            if constexpr (std::is_void_v<std::invoke_result_t<F, Ui&, RowRange>>) {
                f(sub, RowRange{first, last});
                sub.reserve(vec2(0.0f, total));
            } else {
                auto out = f(sub, RowRange{first, last});
                sub.reserve(vec2(0.0f, total));
                return out;
            }
        });
    }

  private:
    template <typename F>
    auto show_inner(Ui& ui, F&& f) -> decltype(f(ui, Rect{})) {
        using R = decltype(f(ui, Rect{}));
        using Holder = std::optional<std::conditional_t<std::is_void_v<R>, std::monostate, R>>;
        const Id id = ui.make_id(id_);
        const float h = height_ ? *height_ : ui.available_height();
        const float w = width_ ? *width_ : ui.available_width();
        const Rect view = ui.allocate(vec2(w, h));
        detail::ScrollState s = ui.ctx->get<detail::ScrollState>(id);
        const float dt = ui.ctx->dt;
        const bool on[2] = {x_, y_};
        const float size[2] = {w, h};
        float max_scroll[2] = {
            std::max(s.axes[0].content - size[0], 0.0f),
            std::max(s.axes[1].content - size[1], 0.0f)};
        const Vec2 wheel = ui.ctx->scroll_area_axes(
            id, view.intersect(ui.clip), ui.layer, x_, y_);
        const float wheel_v[2] = {wheel.x, wheel.y};
        const float limit = ui.ctx->theme.reduce_motion ? 0.5f : 46.0f;
        float shown[2] = {0.0f, 0.0f};
        for (int a = 0; a < 2; ++a) {
            detail::ScrollAxis& ax = s.axes[a];
            if (!on[a]) {
                ax = detail::ScrollAxis{};
                continue;
            }
            if (wheel_v[a] != 0.0f) {
                ax.target -= wheel_v[a];
                s.last_move = ui.ctx->time;
                ui.ctx->add_scroll_energy(wheel_v[a] * 0.004f);
            }
            // Past the ends the target is pulled back, so it gives and
            // returns.
            const float over = ax.target - std::clamp(ax.target, 0.0f, max_scroll[a]);
            if (over != 0.0f) {
                ax.target = std::clamp(ax.target, 0.0f, max_scroll[a]) + rubber_band(over, limit);
                const float back = std::exp(-dt * 11.0f);
                const float o = ax.target - std::clamp(ax.target, 0.0f, max_scroll[a]);
                ax.target = std::clamp(ax.target, 0.0f, max_scroll[a])
                          + (std::abs(o) < 0.4f ? 0.0f : o * back);
                ui.ctx->request_repaint();
            }
            if (ax.offset.step_within(
                    ax.target, Tuning::make(0.17f, 1.0f), dt, POINTS)) {
                s.last_move = ui.ctx->time;
                ui.ctx->request_repaint();
            }
            shown[a] = std::round(ax.offset.value * ui.ctx->pixels_per_point)
                     / ui.ctx->pixels_per_point;
        }
        const float off[2] = {s.axes[0].offset.value, s.axes[1].offset.value};

        const Rect old_clip = ui.clip;
        const std::uint32_t old_mask = ui.mask;
        // Room for shadows and for glass that swells under a press, on the
        // sides that do not scroll.
        const Vec2 room =
            vec2(x_ ? 0.0f : 30.0f, y_ ? 0.0f : 30.0f);
        const Rect sides = view.expand2(room);
        ui.clip = ui.clip.intersect(sides);
        const auto edge = [](float o, float m) {
            return std::clamp(o / 24.0f, 0.0f, 1.0f) * (m > 0.5f ? 1.0f : 0.0f);
        };
        const Feather feather{
            fade_.left * edge(off[0], max_scroll[0]),
            fade_.top * edge(off[1], max_scroll[1]),
            fade_.right * edge(max_scroll[0] - off[0], max_scroll[0]),
            fade_.bottom * edge(max_scroll[1] - off[1], max_scroll[1])};
        if (fade_.left + fade_.right + fade_.top + fade_.bottom > 0.0f) {
            ui.mask = ui.painter().add_mask(sides, 0.0f, false, feather);
        }
        // A vertical area centers a column narrower than itself.
        const float column =
            (content_width_ && !x_) ? std::min(*content_width_, view.width()) : view.width();
        const float indent = std::max((view.width() - column) * 0.5f, 0.0f);
        const Vec2 min = vec2(
            view.min.x - shown[0] + indent, view.min.y - shown[1] + inset_top_);
        const Rect visible = Rect::from_min_size(vec2(off[0], off[1]), view.size());
        const bool revealing = ui.ctx->reveal.has_value() && !ui.ctx->reveal_rect.has_value();
        Holder out;
        Vec2 used;
        if (x_ && !y_) {
            const Rect body{min, vec2(min.x + 1.0e5f, view.max.y - inset_bottom_)};
            auto res = ui.row_sized(id, body, [&](Ui& sub) { return f(sub, visible); });
            used = res.second;
            if constexpr (!std::is_void_v<R>) {
                out = std::move(res.first);
            }
        } else {
            const float width = x_ ? (content_width_ ? *content_width_ : 1.0e5f) : column;
            const Rect body{min, vec2(min.x + width, min.y + 1.0e5f)};
            auto res =
                ui.in_rect_sized_id(id, body, [&](Ui& sub) { return f(sub, visible); });
            used = res.second;
            if constexpr (!std::is_void_v<R>) {
                out = std::move(res.first);
            }
        }
        ui.clip = old_clip;
        ui.mask = old_mask;
        // A widget inside got focus from the keyboard or a screen reader:
        // scroll just far enough to show it.
        if (revealing && ui.ctx->reveal_rect) {
            constexpr float MARGIN = 12.0f;
            const float shown_range[2][2] = {
                {view.min.x + MARGIN, view.max.x - MARGIN},
                {view.min.y + inset_top_ + MARGIN, view.max.y - inset_bottom_ - MARGIN}};
            const Rect target = *ui.ctx->reveal_rect;
            const float wanted[2][2] = {
                {target.min.x, target.max.x}, {target.min.y, target.max.y}};
            for (int a = 0; a < 2; ++a) {
                const float start = shown_range[a][0];
                const float end = shown_range[a][1];
                const float low = wanted[a][0];
                const float high = wanted[a][1];
                const float shift = low < start     ? low - start
                                    : high > end   ? std::min(high - end, low - start)
                                                   : 0.0f;
                if (on[a] && shift != 0.0f) {
                    s.axes[a].target =
                        std::clamp(s.axes[a].target + shift, 0.0f, max_scroll[a]);
                    s.last_move = ui.ctx->time;
                    ui.ctx->request_repaint();
                }
            }
        }
        const float content[2] = {used.x, used.y + inset_top_ + inset_bottom_};
        for (int a = 0; a < 2; ++a) {
            if (on[a] && std::abs(content[a] - s.axes[a].content) > 0.5f) {
                s.axes[a].content = content[a];
                ui.ctx->request_repaint();
            }
        }

        // Scroll bars.
        const bool recent = ui.ctx->time - s.last_move < 0.9;
        bool engaged = false;
        struct BarDraw {
            int axis;
            Id id;
            bool hot;
            float start;
            float len;
        };
        std::vector<BarDraw> bars;
        for (int a = 0; a < 2; ++a) {
            if (!on[a] || max_scroll[a] <= 1.0f) {
                continue;
            }
            const float t0 =
                a == 1 ? view.min.y + std::max(inset_top_, 6.0f)
                       : view.min.x + 6.0f;
            const float t1 =
                a == 1 ? view.max.y - std::max(inset_bottom_, 6.0f)
                       : view.max.x - ((on[1] && max_scroll[1] > 1.0f) ? 14.0f : 6.0f);
            detail::ScrollAxis& ax = s.axes[a];
            const float track = t1 - t0;
            // An area too short for a bar shows none.
            if (track < 8.0f) {
                continue;
            }
            float len =
                std::clamp(size[a] / ax.content * track, std::min(28.0f, track), track);
            const float over =
                std::abs(off[a] - std::clamp(off[a], 0.0f, max_scroll[a]));
            len = std::max(len - over * 0.6f, 12.0f);
            const float start =
                t0 + (track - len) * std::clamp(off[a] / max_scroll[a], 0.0f, 1.0f);
            const float reach = 10.0f + bar_inset_;
            const Rect hit =
                a == 1
                    ? Rect{vec2(view.max.x - reach, start), vec2(view.max.x, start + len)}
                    : Rect{vec2(start, view.max.y - reach), vec2(start + len, view.max.y)};
            const Response r = ui.interact(id.with("bar", a), hit, Sense::Drag);
            const float p0 = a == 1 ? ui.ctx->input.press_origin.y
                                    : ui.ctx->input.press_origin.x;
            if (r.pressed) {
                ax.grab = p0 - start;
            }
            if (r.held && r.pointer) {
                const float p = a == 1 ? r.pointer->y : r.pointer->x;
                ax.target = std::clamp(
                                (p - ax.grab - t0) / std::max(track - len, 1.0f), 0.0f, 1.0f)
                          * max_scroll[a];
                ax.offset.set(ax.target);
            }
            engaged = engaged || r.hovered || r.held;
            bars.push_back(BarDraw{a, r.id, r.hovered || r.held, start, len});
        }
        if (s.bar.step(recent || engaged ? 1.0f : 0.0f, Tuning::make(0.3f, 1.0f), dt)) {
            ui.ctx->request_repaint();
        } else if (recent) {
            // The bars rest until they start to fade.
            const double left = 0.9 - (ui.ctx->time - s.last_move);
            ui.ctx->request_repaint_after(std::chrono::duration<double>(std::max(left, 0.001)));
        }
        const Color c =
            Color::black(0.38f).lerp(Color::white(0.45f), ui.surface.darkness());
        const float alpha = s.bar.value;
        for (const BarDraw& bar : bars) {
            const float wide =
                ui.ctx->animate_bool(bar.id.with("wide"), bar.hot, Tuning::SNAP());
            const float bw = 4.0f + 3.0f * wide;
            const float i = bar_inset_;
            const Rect r =
                bar.axis == 1
                    ? Rect{vec2(view.max.x - i - bw, bar.start),
                           vec2(view.max.x - i, bar.start + bar.len)}
                    : Rect{vec2(bar.start, view.max.y - i - bw),
                           vec2(bar.start + bar.len, view.max.y - i)};
            ui.painter().fill(r, Corner::capsule(), c.fade(alpha));
        }
        ui.ctx->set(id, s);
        if constexpr (!std::is_void_v<R>) {
            return std::move(*out);
        }
    }

    std::optional<float> height_;
    std::optional<float> width_;
    bool x_ = false;
    bool y_ = true;
    std::optional<float> content_width_;
    Feather fade_;
    float inset_top_ = 0.0f;
    float inset_bottom_ = 0.0f;
    float bar_inset_ = 4.0f;
    std::string_view id_ = "scroll";
};

/// Scroll position of the area `id` inside `ui`, for saving and restoring.
inline Vec2 scroll_offset(Ui& ui, std::string_view id) {
    const detail::ScrollState s = ui.ctx->get<detail::ScrollState>(ui.make_id(id));
    return vec2(s.axes[0].target, s.axes[1].target);
}

/// Jump the area `id` inside `ui` to `offset`. Call before the area is shown.
inline void set_scroll_offset(Ui& ui, std::string_view id, const Vec2& offset) {
    const Id key = ui.make_id(id);
    detail::ScrollState s = ui.ctx->get<detail::ScrollState>(key);
    const float v[2] = {offset.x, offset.y};
    for (int a = 0; a < 2; ++a) {
        s.axes[a].target = std::max(v[a], 0.0f);
        s.axes[a].offset.set(std::max(v[a], 0.0f));
    }
    ui.ctx->set(key, s);
}

}  // namespace fluido
