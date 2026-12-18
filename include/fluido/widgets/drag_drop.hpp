// Port of widgets/drag_drop.rs: pick up content, carry it on a lifted glass
// plate and drop it on a target that accepts its payload type.

#pragma once

#include <fluido/animation.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/material.hpp>
#include <fluido/paint.hpp>
#include <fluido/theme.hpp>
#include <fluido/ui.hpp>

#include <algorithm>
#include <any>
#include <cmath>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace fluido {
namespace detail {

/// Movement in points before a press turns into a drag.
inline constexpr float DRAG_SLOP = 6.0f;

/// The lift of a drag source: how far it has risen off the page, and where
/// its lifted copy is.
struct DragGrab {
    Spring lift;
    SpringRect shape;
    /// Smoothed speed of the copy while it follows the pointer, in points
    /// per second. A drop carries it on, so the copy flies on from where it
    /// was let go.
    Vec2 velocity;
    /// The copy follows the pointer.
    bool carried = false;
    /// The copy is on its way to its place after a drop or a cancel. The
    /// item in the list stays hidden until it is there.
    bool landing = false;
    /// The copy is over its place and fading into it.
    bool arrived = false;
};

/// Payload of a reordered list item.
struct ReorderPayload {
    Id list;
    std::size_t from = 0;
};

/// Where a reordered list makes room for the dragged item.
struct ReorderState {
    /// A drag over this list is running.
    bool active = false;
    /// The slot among the other items that has the gap.
    std::size_t slot = 0;
    /// Height of the gap: the dragged item and one spacing.
    float height = 0.0f;
};

template <typename P, typename F>
Response drag_source_with_id(Ui& ui, const Id& id, P payload, F&& f) {
    const bool dragging = ui.ctx->dragged_id() == id;
    const Id lift_id = id.with("lift");
    DragGrab grab = ui.ctx->get<DragGrab>(lift_id);
    const float old = ui.opacity;
    const float lift0 = std::clamp(grab.lift.value, 0.0f, 1.0f);
    // While the copy lands, it alone shows the item. It hands over to the
    // slot in one frame once it has set down exactly on it, so the item
    // is never seen twice.
    const bool landing = grab.landing;
    ui.opacity *= landing ? 0.0f
                          // The slot stays as a faint outline of what was
                          // picked up.
                          : 1.0f - 0.72f * lift0;
    const Rect rect = ui.scope_id(id.with("slot"), f);
    ui.opacity = old;
    Response r = ui.interact(id, rect, Sense::Drag);
    if (r.hovered && !dragging) {
        ui.ctx->cursor = Cursor::Grab;
    }
    if (r.held && !dragging && !ui.ctx->dragged_id() && r.pointer
        && (*r.pointer - ui.ctx->input.press_origin).length() > DRAG_SLOP) {
        const Vec2 grab_at = ui.ctx->input.press_origin - rect.min;
        ui.ctx->start_drag(id, std::any(payload), grab_at, rect.size());
    }
    const bool dragging_now = ui.ctx->dragged_id() == id;

    // The item lifts as soon as it is pressed, follows the pointer into
    // the drag without a jump, and settles back into its slot when let
    // go. Where the press started, the lifted copy is exactly on the
    // slot, so the drag picks it up where it already is.
    const bool held = dragging_now || r.held;
    std::optional<Rect> place;
    if (dragging_now) {
        place = ui.ctx->drag_rect();
    } else if (held && r.pointer) {
        place = rect.translate(*r.pointer - ui.ctx->input.press_origin);
    }
    const float dt = ui.ctx->dt;
    bool moving = false;
    if (place) {
        if (grab.carried && dt > 0.0f) {
            const Vec2 v = (place->center() - grab.shape.rect().center()) / dt;
            grab.velocity = grab.velocity.lerp(v, 0.35f);
        } else {
            grab.velocity = Vec2::ZERO();
        }
        grab.shape = SpringRect::make(*place);
        grab.carried = true;
        grab.landing = false;
        grab.arrived = false;
    } else {
        if (grab.carried) {
            // Let go: the copy keeps the speed it had and curves into
            // its place from there.
            const float v = grab.velocity.length();
            const Vec2 capped =
                v > 2600.0f ? grab.velocity * (2600.0f / v) : grab.velocity;
            grab.shape.center.x.velocity = capped.x;
            grab.shape.center.y.velocity = capped.y;
            grab.carried = false;
            grab.landing = true;
            grab.arrived = false;
        }
        const Tuning fly = ui.ctx->tuning(Tuning::make(0.36f, 0.84f));
        const Tuning size = ui.ctx->tuning(Tuning::make(0.3f, 0.9f));
        moving |= grab.shape.step_within(rect, fly, size, dt, POINTS);
    }
    // It stays lifted on the way and sets down once it is over its place.
    const float away = (grab.shape.rect().center() - rect.center()).length();
    grab.arrived = grab.landing && away < 1.0f;
    const bool up = held || (grab.landing && !grab.arrived);
    const Tuning tuning = ui.ctx->tuning(
        up ? Tuning::make(0.22f, 0.74f) : Tuning::make(0.24f, 0.8f));
    moving |= grab.lift.step(up ? 1.0f : 0.0f, tuning, dt);
    if (grab.landing && !up && std::abs(grab.lift.value) < 0.004f
        && std::abs(grab.lift.velocity) < 0.05f) {
        grab.landing = false;
        grab.arrived = false;
        grab.lift = Spring::make(0.0f);
        ui.ctx->request_repaint();
    }
    if (moving) {
        ui.ctx->request_repaint();
    }
    const float lift = grab.lift.value;
    if (held || landing || grab.landing || lift > 0.01f) {
        const Rect at = grab.shape.rect();
        // Set down on whole pixels, as the slot is.
        const Rect drawn =
            (grab.arrived && lift < 0.3f) ? rect
                                          : Rect::from_center_size(at.center(), rect.size());
        const std::size_t layer =
            ui.ctx->layer(Id::make("drag and drop"), Order::Tooltip);
        Ui lifted(*ui.ctx, layer, id.with("lifted"), drawn);
        lifted.spacing = ui.spacing;
        // A plate of glass carries the content and swells as it lifts.
        const Rect plate = drawn.expand(10.0f * std::clamp(lift, 0.0f, 1.2f));
        Material m = ui.ctx->theme.regular;
        m.shadow *= 1.0f + 0.6f * std::clamp(lift, 0.0f, 1.0f);
        Glass g = Glass::make(
                      plate,
                      Corner::radius_of(12.0f + 6.0f * std::clamp(lift, 0.0f, 1.0f)), m)
                      .with_presence(std::clamp(lift, 0.0f, 1.0f));
        const Surface plate_surface =
            ui.ctx->prepare_glass(id.with("plate"), g, true).surface();
        // Low on the page the content takes the colors it has in its slot,
        // so handing over to the slot shows no change.
        lifted.surface = lift > 0.35f ? plate_surface : ui.surface;
        lifted.painter().glass(g);
        lifted.opacity = landing ? 1.0f : smoothstep(0.0f, 0.5f, lift);
        f(lifted);
        r.changed = dragging_now;
    }
    ui.ctx->set(lift_id, grab);
    return r;
}

}  // namespace detail

/// Content that can be picked up and dropped on a `drop_zone` that accepts
/// payloads of the same type. `f` draws the content; while it is dragged,
/// `f` runs a second time to draw the lifted copy under the pointer. The id
/// is combined with the id of this `Ui`.
template <typename P, typename F>
Response drag_source(Ui& ui, const Id& id, P payload, F&& f) {
    return detail::drag_source_with_id(
        ui, ui.make_id(id), std::move(payload), std::forward<F>(f));
}

/// `drag_source` with an id used as it is, not combined with the id of this
/// `Ui`. Give an item the same id in every list it can be dropped in, and it
/// lands where it was let go when it moves from one list to another.
template <typename P, typename F>
Response drag_source_id(Ui& ui, const Id& id, P payload, F&& f) {
    return detail::drag_source_with_id(ui, id, std::move(payload), std::forward<F>(f));
}

namespace detail {

/// Draws the highlight of a drop zone that a payload is over.
inline void drop_zone_highlight(Ui& ui, const Id& zone_id, const Rect& rect, bool over) {
    const float t = ui.ctx->animate_bool(zone_id.with("over"), over, Tuning::SNAP());
    if (t > 0.005f) {
        const Color c = ui.ctx->theme.accent;
        Painter p = ui.painter();
        p.fill(rect.expand(4.0f), 14.0f, c.alpha(0.10f * t));
        p.stroke(rect.expand(4.0f), 14.0f, 2.0f, c.alpha(0.65f * t));
    }
}

}  // namespace detail

/// Region that accepts dropped payloads of type `P`. It is at least
/// `min_size` large and lights up while a matching payload is over it.
/// Returns the payload in the frame it is dropped; with a callback that
/// returns a value, that value comes with it.
template <typename P, typename F>
auto drop_zone(Ui& ui, const Id& id, const Vec2& min_size, F&& f) {
    using R = std::invoke_result_t<F, Ui&>;
    const Id zone_id = ui.make_id(id);
    if constexpr (std::is_void_v<R>) {
        const Rect rect = ui.scope_id(zone_id, [&](Ui& sub) {
            f(sub);
            sub.reserve(min_size);
        });
        detail::drop_zone_highlight(ui, zone_id, rect, ui.ctx->template drag_over<P>(rect));
        return ui.ctx->template take_drop<P>(rect);
    } else {
        auto out_with_rect = ui.scope_id(zone_id, [&](Ui& sub) -> R {
            auto out = f(sub);
            sub.reserve(min_size);
            return out;
        });
        const Rect rect = out_with_rect.second;
        detail::drop_zone_highlight(ui, zone_id, rect, ui.ctx->template drag_over<P>(rect));
        return std::make_pair(
            std::move(out_with_rect.first), ui.ctx->template take_drop<P>(rect));
    }
}

/// A vertical list whose items can be dragged into a new order. While an
/// item is dragged, the others move apart to show where it will land. Items
/// are hashed for the id of each one, so equal items need something that
/// tells them apart. Returns `true` in the frame the order changed.
template <typename T, typename F>
bool reorder(Ui& ui, const Id& list_id, std::vector<T>& items, F&& f) {
    const Id list = ui.make_id(list_id);
    std::vector<Id> ids;
    ids.reserve(items.size());
    for (const T& item : items) {
        ids.push_back(ui.make_id(list, item));
    }
    std::optional<std::size_t> dragged;
    if (const auto d = ui.ctx->template dragged<detail::ReorderPayload>()) {
        if (d->list == list && d->from < items.size()) {
            dragged = d->from;
        }
    }
    detail::ReorderState state = ui.ctx->get<detail::ReorderState>(list);
    const auto gap_id = [&](std::size_t slot) { return list.with("gap", slot); };

    const auto draw_item = [&](std::size_t i) -> Response {
        detail::ReorderPayload payload{list, i};
        return detail::drag_source_with_id(
            ui, ids[i], payload, [&](Ui& sub) { f(sub, items[i]); });
    };

    if (!dragged) {
        if (state.active) {
            // The drag ended without a drop: the item is back in its place,
            // which its gap was holding.
            for (std::size_t slot = 0; slot <= items.size(); ++slot) {
                ui.ctx->set(gap_id(slot), Spring::make(0.0f));
            }
            ui.ctx->set(list, detail::ReorderState{});
        }
        for (std::size_t i = 0; i < items.size(); ++i) {
            draw_item(i);
        }
        return false;
    }
    const std::size_t from = *dragged;

    if (!state.active) {
        // The drag just started. Open a gap where the item was, at once,
        // so nothing moves yet.
        const float height =
            (ui.ctx->drag_rect() ? ui.ctx->drag_rect()->height() : 0.0f) + ui.spacing;
        state = detail::ReorderState{true, from, height};
        ui.ctx->set(gap_id(from), Spring::make(height));
    }

    // Lay out the other items with an animated gap before each one, and
    // remember where they were before the drag started.
    std::vector<float> centers;
    centers.reserve(items.size());
    Rect area = Rect::NOTHING();
    float gaps = 0.0f;
    std::size_t slot = 0;
    const auto reorder_gap = [&](const Id& gap, bool open, float height) {
        const float g = std::max(ui.ctx->animate(gap, open ? height : 0.0f, Tuning::SMOOTH()), 0.0f);
        if (g > 0.25f) {
            ui.space(g);
        }
        return g;
    };
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i == from) {
            // The dragged item takes no space. It is still drawn, hidden,
            // because its drag source draws the lifted copy.
            const Rect rest = Rect::from_min_size(
                ui.next_pos(), vec2(ui.available_width(), 1.0e5f));
            ui.in_rect_id(
                Id::make("dragged", i), rest, [&](Ui& sub) {
                    sub.opacity = 0.0f;
                    detail::drag_source_with_id(
                        sub, ids[i], detail::ReorderPayload{list, from},
                        [&](Ui& item_ui) { f(item_ui, items[i]); });
                });
            continue;
        }
        gaps += reorder_gap(gap_id(slot), state.slot == slot, state.height);
        const Rect rect = draw_item(i).rect;
        const float below_dragged = i > from ? state.height : 0.0f;
        centers.push_back(rect.center().y - gaps + below_dragged);
        area = area.union_with(rect);
        slot += 1;
    }
    reorder_gap(gap_id(slot), state.slot == slot, state.height);

    // The item lands before the first item whose center is below its own.
    // Outside the list it goes back to where it came from.
    const Rect reach = area.expand2(vec2(48.0f, 28.0f + state.height));
    std::size_t target = from;
    if (const auto lifted = ui.ctx->drag_rect()) {
        if (ui.ctx->input.pointer && reach.contains(*ui.ctx->input.pointer)) {
            target = 0;
            for (const float c : centers) {
                if (c < lifted->center().y) {
                    ++target;
                }
            }
        }
    }
    state.slot = target;
    ui.ctx->set(list, state);

    if (ui.ctx->take_drop<detail::ReorderPayload>(reach)) {
        const T item = items[from];
        items.erase(items.begin() + static_cast<std::ptrdiff_t>(from));
        items.insert(
            items.begin() + static_cast<std::ptrdiff_t>(std::min(target, items.size())),
            item);
        // The item now fills the gap that was open for it.
        for (std::size_t s = 0; s <= items.size(); ++s) {
            ui.ctx->set(gap_id(s), Spring::make(0.0f));
        }
        ui.ctx->set(list, detail::ReorderState{});
        return true;
    }
    return false;
}

}  // namespace fluido
