#include "widgets/toast.hpp"
#include <fluido/widgets/popup.hpp>

#include <fluido/context.hpp>

#include "rendering/draw_data.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace fluido {

namespace {

/// Rust `f32::clamp`.
inline float clamp(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

}  // namespace

// --- Response ---------------------------------------------------------------

Response Response::idle(const Id& id, const Rect& rect, const std::optional<Vec2>& pointer) {
    Response r;
    r.id = id;
    r.rect = rect;
    r.pointer = pointer;
    return r;
}

// --- Context ----------------------------------------------------------------

Context::Context() : paint_owned_(std::make_unique<Paint>()) {}
Context::~Context() = default;
Context::Context(Context&&) noexcept = default;
Context& Context::operator=(Context&&) noexcept = default;

void Context::begin_frame(
    const Vec2& size,
    float ppp,
    double time_,
    const std::vector<Event>& events) {
    // A long idle gap must not turn into one huge animation step.
    dt = clamp(static_cast<float>(time_ - time), 0.0f, 1.0f / 24.0f);
    time = time_;
    ++frame;
    pixels_per_point = ppp;
    screen = Rect::from_min_size(Vec2::ZERO(), size);
    cursor = Cursor::Default;
    repaint_ = false;
    relayout_ = false;
    repaint_at_ = std::nullopt;
    hidden_ = 0;
    ime_area = std::nullopt;
    reveal_rect = std::nullopt;
    input.begin(events, time);
    access_.nodes.clear();
    access_.requests.clear();
    for (const Event& e : events) {
        if (const auto* access = std::get_if<Event::Access>(&e.data)) {
            access_request(access->id, access->action);
        }
    }
    paint().begin(ppp);
    paint().glass_tint = theme.glass_tint;
    paint().reduce_transparency = theme.reduce_transparency;
    paint().increase_contrast = theme.increase_contrast;
    text.begin_frame(ppp, time);

    std::swap(hits_, prev_hits_);
    hits_.clear();
    hovered_ = std::nullopt;
    scroll_target_[0] = std::nullopt;
    scroll_target_[1] = std::nullopt;
    if (input.pointer) {
        const Vec2 p = *input.pointer;
        // The topmost hit under the pointer, plus the topmost scroll hit
        // per axis.
        std::optional<std::tuple<Order, std::uint64_t, std::size_t>> best_key;
        std::optional<Hit> best;
        std::optional<std::tuple<Order, std::uint64_t, std::size_t>> best_scroll_key[2];
        std::optional<Hit> best_scroll[2];
        for (std::size_t i = 0; i < prev_hits_.size(); ++i) {
            const Hit& h = prev_hits_[i];
            if (!h.rect.contains(p)) {
                continue;
            }
            const Layer& l = layers_[h.layer];
            const auto key = std::make_tuple(l.order, l.z, i);
            if (h.scroll == 0) {
                if (!best_key || key > *best_key) {
                    best_key = key;
                    best = h;
                }
                continue;
            }
            for (int axis = 0; axis < 2; ++axis) {
                if ((h.scroll & (1u << axis)) != 0
                    && (!best_scroll_key[axis] || key > *best_scroll_key[axis])) {
                    best_scroll_key[axis] = key;
                    best_scroll[axis] = h;
                }
            }
        }
        // A scroll area below an opaque layer does not scroll.
        const auto top = best_key ? std::make_pair(std::get<0>(*best_key), std::get<1>(*best_key))
                                  : std::optional<std::pair<Order, std::uint64_t>>();
        for (int axis = 0; axis < 2; ++axis) {
            if (best_scroll[axis]) {
                const Layer& l = layers_[best_scroll[axis]->layer];
                if (!top || std::make_pair(l.order, l.z) >= *top) {
                    scroll_target_[axis] = best_scroll[axis]->id;
                }
            }
        }
        if (best) {
            hovered_ = best->id;
            if (input.pressed) {
                if (best->sense != Sense::Hover) {
                    active_ = best->id;
                }
                // Raise the clicked window.
                ++z_top_;
                layers_[best->layer].z = z_top_;
            }
        }
    }
    if (input.pressed) {
        focus_by_key_ = false;
        if (hovered_ != focus_) {
            focus_ = std::nullopt;
        }
    }
    if (drag_ && input.take_key(Key::Escape())) {
        drag_.reset();
        active_ = std::nullopt;
    }
    if (input.take_key(Key::Tab())) {
        move_focus(input.modifiers.shift ? -1 : 1);
    }
    focus_list_.clear();
    focus_seen_ = false;

    // The virtual light stays put, except for device tilt and a hint of
    // movement while scrolling.
    float target = tilt_.x + scroll_energy_ * 0.22f;
    scroll_energy_ *= std::exp(-dt * 9.0f);
    if (theme.reduce_motion) {
        target = 0.0f;
    }
    if (light_.step(target, Tuning::make(0.55f, 1.0f), dt)) {
        repaint_ = true;
    }
}

void Context::end_frame() {
    // A focused widget is revealed once. Give up on one that is not drawn.
    if (reveal) {
        if (reveal_rect) {
            reveal.reset();
        } else if (reveal->second > 0) {
            --reveal->second;
        } else {
            reveal.reset();
        }
    }
    detail::show_toasts(*this);
    if (input.released || !input.down) {
        active_ = std::nullopt;
        if (drag_) {
            drag_.reset();
            repaint_ = true;
        }
    }
    if (drag_) {
        repaint_ = true;
    }
    if (focus_ && !focus_seen_) {
        focus_ = std::nullopt;
    }
    // Forget the state of widgets that have not been drawn for a while.
    // Both the frames and the time must have passed, so a window that
    // draws all the time, such as one with a level meter, keeps the state
    // of a page it left a moment ago.
    if (frame % 600 == 0) {
        const auto keep = retention_;
        for (auto it = states_.begin(); it != states_.end();) {
            if (frame - it->second.used_frame < 1200 || time - it->second.used_time < keep) {
                ++it;
            } else {
                it = states_.erase(it);
            }
        }
        for (auto it = adapt_.begin(); it != adapt_.end();) {
            if (frame - it->second.used < 1200 || time - it->second.used_time < keep) {
                ++it;
            } else {
                it = adapt_.erase(it);
            }
        }
        for (auto it = morphs_.begin(); it != morphs_.end();) {
            if (frame - it->second.seen < 1200) {
                ++it;
            } else {
                it = morphs_.erase(it);
            }
        }
    }
    std::vector<std::size_t> order;
    order.reserve(layers_.size());
    for (std::size_t i = 0; i < layers_.size(); ++i) {
        if (layers_[i].used == frame) {
            order.push_back(i);
        }
    }
    std::sort(
        order.begin(),
        order.end(),
        [this](std::size_t a, std::size_t b) {
            const auto ka = std::make_tuple(layers_[a].order, layers_[a].z, a);
            const auto kb = std::make_tuple(layers_[b].order, layers_[b].z, b);
            return ka < kb;
        });
    paint().flatten(order);
    drawn_ = std::move(order);
    const float a = light_.value;
    DrawData& d = paint().data;
    d.clear = clear_color.to_array();
    d.light = {std::sin(a), -std::cos(a)};
    d.time = static_cast<float>(time);
    d.ppp = pixels_per_point;
    d.quality = quality == Quality::Auto
                    ? QUALITY_AUTO
                    : static_cast<std::uint8_t>(
                          quality == Quality::Reduced ? 1 : (quality == Quality::Low ? 2 : 0));
    if (input.pending() || text.needs_rebuild()) {
        repaint_ = true;
    }
    // Glyphs drawn before the atlas grew point at the old layout of it.
    if (text.take_grown()) {
        relayout_ = true;
    }
}

void Context::request_repaint() {
    repaint_ = true;
}

bool Context::wants_repaint() const {
    return repaint_;
}

void Context::request_repaint_after(std::chrono::duration<double> delay) {
    const double at = time + delay.count();
    repaint_at_ = repaint_at_ ? std::min(*repaint_at_, at) : std::optional<double>(at);
}

std::optional<double> Context::repaint_deadline() const {
    return repaint_at_;
}

Waker Context::waker() const {
    return waker_;
}

void Context::set_waker(Waker waker) {
    waker_ = std::move(waker);
}

void Context::set_retention(std::chrono::duration<double> keep) {
    retention_ = keep.count();
}

void Context::request_relayout() {
    if (hidden_ == 0) {
        relayout_ = true;
    }
}

std::tuple<bool, bool, std::optional<double>> Context::enter_hidden() {
    ++hidden_;
    return {repaint_, relayout_, repaint_at_};
}

void Context::leave_hidden(const std::tuple<bool, bool, std::optional<double>>& saved) {
    --hidden_;
    // What is not shown asks for no frames.
    repaint_ = std::get<0>(saved);
    relayout_ = std::get<1>(saved);
    repaint_at_ = std::get<2>(saved);
}

bool Context::is_hidden() const {
    return hidden_ > 0;
}

bool Context::wants_relayout() const {
    return relayout_;
}

void Context::set_tilt(const Vec2& tilt) {
    tilt_ = tilt;
}

void Context::add_scroll_energy(float v) {
    scroll_energy_ = clamp(scroll_energy_ + v, -1.0f, 1.0f);
}

float Context::animate(const Id& id, float target, const Tuning& tuning) {
    Spring s = get<Spring>(id);
    if (s.step(target, this->tuning(tuning), dt)) {
        repaint_ = true;
    }
    set(id, s);
    return s.value;
}

float Context::animate_bool(const Id& id, bool on, const Tuning& tuning) {
    return animate(id, on ? 1.0f : 0.0f, tuning);
}

Spring2d Context::animate_vec2(const Id& id, const Vec2& target, const Tuning& tuning) {
    Spring2d s = get<Spring2d>(id);
    if (s.step(target, this->tuning(tuning), dt)) {
        repaint_ = true;
    }
    set(id, s);
    return s;
}

Tuning Context::tuning(const Tuning& t) const {
    if (theme.reduce_motion) {
        return Tuning::make(std::min(t.response, 0.25f), 1.0f);
    }
    return t;
}

std::size_t Context::layer(const Id& id, Order order) {
    std::size_t i = 0;
    bool found = false;
    for (; i < layers_.size(); ++i) {
        if (layers_[i].id == id) {
            found = true;
            break;
        }
    }
    if (!found) {
        ++z_top_;
        // Reuse slots of layers that are gone.
        Layer l{id, order, z_top_, frame};
        std::size_t slot = layers_.size();
        for (std::size_t k = 0; k < layers_.size(); ++k) {
            if (frame - layers_[k].used > 240) {
                slot = k;
                break;
            }
        }
        if (slot < layers_.size()) {
            layers_[slot] = l;
            i = slot;
        } else {
            layers_.push_back(l);
            i = layers_.size() - 1;
        }
        // Content that is not shown does not raise or keep its layer.
        if (hidden_ > 0) {
            paint().ensure_layer(i);
            return i;
        }
    } else if (hidden_ > 0) {
        // Content that is not shown does not raise or keep its layer.
        paint().ensure_layer(i);
        return i;
    }
    if (layers_[i].used + 1 < frame) {
        // Reappearing layers go to the front of their order.
        ++z_top_;
        layers_[i].z = z_top_;
    }
    layers_[i].order = order;
    layers_[i].used = frame;
    paint().ensure_layer(i);
    return i;
}

Painter Context::painter(std::size_t layer, const Rect& clip) {
    paint().ensure_layer(layer);
    return Painter(paint(), text, layer, clip, hidden_ > 0);
}

Painter Context::background() {
    const std::size_t l = layer(Id::make("background"), Order::Background);
    // The scene texture is padded; cover that too.
    const Rect r = screen.expand(64.0f);
    return painter(l, r);
}

Response Context::interact(
    const Id& id,
    const Rect& rect,
    const Rect& clip,
    std::size_t layer,
    Sense sense) {
    if (hidden_ > 0) {
        return Response::idle(id, rect, std::nullopt);
    }
    if (reveal && reveal->first == id) {
        reveal_rect = rect;
    }
    const Rect visible = rect.intersect(clip);
    if (visible.is_positive()) {
        hits_.push_back(Hit{id, visible, layer, sense, 0});
    }
    const bool hovered =
        hovered_ == std::optional<Id>(id) && (!active_ || active_ == std::optional<Id>(id));
    const bool held = active_ == std::optional<Id>(id) && (input.down || input.released);
    const bool focused = focus_ == std::optional<Id>(id);
    const bool key_click =
        (focused && focus_by_key_ && (sense == Sense::Click || sense == Sense::Press)
         && (input.key(Key::Enter()) || input.key(Key::Space())))
        || (sense != Sense::Hover && access_requested(id, Action::click()));
    const bool pointer_click = [sense, held, hovered, this]() {
        switch (sense) {
            case Sense::Hover: return false;
            case Sense::Press: return held && input.pressed;
            case Sense::Click:
            case Sense::Drag: return held && input.released && hovered;
        }
        return false;
    }();
    // The app reacts to a click after this frame has laid out what it
    // showed before, so the next frame has to follow without waiting for
    // more input.
    if ((pointer_click || key_click || (held && input.released)) && hidden_ == 0) {
        repaint_ = true;
    }
    Response r;
    r.id = id;
    r.rect = rect;
    r.hovered = hovered;
    r.held = held && input.down;
    r.pressed = held && input.pressed;
    r.released = held && input.released;
    r.clicked = pointer_click || key_click;
    r.double_clicked = held && input.pressed && input.double_clicked;
    r.secondary_clicked = hovered && input.secondary_clicked;
    r.focused = focused;
    r.changed = false;
    r.delta = held ? input.delta : Vec2::ZERO();
    r.pointer = input.pointer;
    return r;
}

void Context::focusable(const Id& id) {
    if (hidden_ > 0) {
        return;
    }
    focus_list_.push_back(id);
    if (access_.on) {
        for (auto it = access_.nodes.rbegin(); it != access_.nodes.rend(); ++it) {
            if (it->id == id) {
                it->focusable = true;
                break;
            }
        }
    }
    if (focus_ == std::optional<Id>(id)) {
        focus_seen_ = true;
    }
}

void Context::set_focus(std::optional<Id> id) {
    focus_ = std::move(id);
    focus_seen_ = true;
}

bool Context::shows_focus(const Id& id) const {
    return focus_ == std::optional<Id>(id) && focus_by_key_;
}

void Context::move_focus(int dir) {
    if (focus_list_.empty()) {
        return;
    }
    const int n = static_cast<int>(focus_list_.size());
    std::optional<int> at;
    for (int i = 0; i < n; ++i) {
        if (focus_list_[static_cast<std::size_t>(i)] == focus_) {
            at = i;
            break;
        }
    }
    int next;
    if (at) {
        next = ((*at + dir) % n + n) % n;
    } else if (dir > 0) {
        next = 0;
    } else {
        next = n - 1;
    }
    focus_ = focus_list_[static_cast<std::size_t>(next)];
    focus_by_key_ = true;
    reveal = std::make_pair(*focus_, std::uint8_t(3));
}

Vec2 Context::scroll_area(const Id& id, const Rect& rect, std::size_t layer) {
    return scroll_area_axes(id, rect, layer, true, true);
}

Vec2 Context::scroll_area_axes(
    const Id& id,
    const Rect& rect,
    std::size_t layer,
    bool x,
    bool y) {
    if (hidden_ > 0 || !rect.is_positive()) {
        return Vec2::ZERO();
    }
    const std::uint8_t scroll =
        static_cast<std::uint8_t>((x ? 1u : 0u) | (y ? 2u : 0u));
    hits_.push_back(Hit{id, rect, layer, Sense::Hover, scroll});
    const Vec2 s = input.scroll;
    return vec2(
        x && scroll_target_[0] == std::optional<Id>(id) ? s.x : 0.0f,
        y && scroll_target_[1] == std::optional<Id>(id) ? s.y : 0.0f);
}

bool Context::is_active(const Id& id) const {
    return active_ == std::optional<Id>(id);
}

void Context::grab(const Id& id) {
    active_ = id;
}

bool Context::any_active() const {
    return active_.has_value();
}

Backdrop Context::backdrop(const Id& id, bool adaptive) {
    const bool dark_theme = theme.dark;
    const bool theme_adaptive = theme.adaptive;
    const std::uint64_t f = frame;
    const float dtf = dt;
    const double now = time;
    auto [it, inserted] = adapt_.try_emplace(id.value);
    if (inserted) {
        it->second.mean = dark_theme ? 0.1f : 0.9f;
        it->second.is_dark = dark_theme;
    }
    Adapt& a = it->second;
    a.used = f;
    a.used_time = now;
    if (!adaptive || !theme_adaptive) {
        a.is_dark = dark_theme;
    } else if (a.known) {
        // Hysteresis keeps the style stable over mid tones. Dark appearance
        // only gives way to really bright content and the other way round.
        const float to_dark = dark_theme ? 0.62f : 0.30f;
        const float to_light = dark_theme ? 0.78f : 0.44f;
        if (a.is_dark && a.mean > to_light) {
            a.is_dark = false;
        } else if (!a.is_dark && a.mean < to_dark) {
            a.is_dark = true;
        }
    }
    bool moving = a.dark.step(
        a.is_dark ? 1.0f : 0.0f, Tuning::make(0.32f, 1.0f), dtf);
    moving |= a.boost.step(
        std::min(a.dev * 4.0f, 1.0f), Tuning::make(0.4f, 1.0f), dtf);
    Backdrop out;
    out.darkness = clamp(a.dark.value, 0.0f, 1.0f);
    out.shadow_boost = clamp(a.boost.value, 0.0f, 1.0f);
    if (moving) {
        repaint_ = true;
    }
    return out;
}

bool Context::apply_stats(const std::vector<std::tuple<std::uint64_t, float, float>>& stats) {
    bool changed = false;
    for (const auto& [k, mean, dev] : stats) {
        const auto it = adapt_.find(k);
        if (it == adapt_.end()) {
            continue;
        }
        Adapt& a = it->second;
        if (!a.known) {
            changed = true;
            a.known = true;
            // First measurement: adopt without a visible transition.
            if (theme.adaptive && a.frame_young(frame)) {
                a.dark = Spring();
            }
        }
        changed |= std::abs(a.mean - mean) > 0.012f || std::abs(a.dev - dev) > 0.02f;
        a.mean = mean;
        a.dev = dev;
    }
    return changed;
}

Backdrop Context::prepare_glass(const Id& id, Glass& glass, bool adaptive) {
    const Backdrop a = backdrop(id, adaptive);
    glass.darkness = a.darkness;
    glass.shadow_boost = a.shadow_boost;
    glass.stat_key = id.value;
    return a;
}

void Context::set_accessibility(bool on) {
    access_.on = on;
    repaint_ = true;
}

bool Context::accessibility() const {
    return access_.on;
}

Node* Context::access_node(const Id& id, Role role, const Rect& rect, std::size_t layer) {
    if (!access_.on || hidden_ > 0) {
        return nullptr;
    }
    Node n(id, role, rect);
    n.layer = layer;
    n.focusable = std::find(focus_list_.begin(), focus_list_.end(), id) != focus_list_.end();
    access_.nodes.push_back(std::move(n));
    return &access_.nodes.back();
}

void Context::access_label(const Id& id, std::string label) {
    for (auto it = access_.nodes.rbegin(); it != access_.nodes.rend(); ++it) {
        if (it->id == id) {
            it->label = std::move(label);
            return;
        }
    }
}

void Context::access_label_since(std::size_t from, std::string_view label) {
    for (std::size_t i = from; i < access_.nodes.size(); ++i) {
        Node& n = access_.nodes[i];
        if (n.label.empty() && n.role != Role::Label) {
            n.label = std::string(label);
        }
    }
}

const std::vector<Node>& Context::access_nodes() const {
    return access_.nodes;
}

AccessTree Context::access_update(std::string_view title) const {
    AccessTree tree;
    tree.title = std::string(title);
    tree.root = root_id();
    tree.screen = screen;
    tree.pixels_per_point = pixels_per_point;
    tree.focus = root_id();
    tree.nodes.reserve(access_.nodes.size() + drawn_.size() + 1);
    std::vector<Id> root_children;
    // A widget drawn twice in one frame keeps its first node.
    std::unordered_set<std::uint64_t> seen;
    seen.reserve(access_.nodes.size() * 2);
    seen.insert(root_id().value);
    for (const std::size_t index : drawn_) {
        const Layer& layer = layers_[index];
        std::vector<Id> children;
        Rect bounds = Rect::NOTHING();
        for (const Node& n : access_.nodes) {
            if (n.layer != index || !seen.insert(n.id.value).second) {
                continue;
            }
            children.push_back(n.id);
            bounds = bounds.union_with(n.rect);
            if (focus_ == std::optional<Id>(n.id)) {
                tree.focus = n.id;
            }
            AccessNode a;
            a.id = n.id;
            a.role = n.role;
            a.rect = n.rect;
            if (n.role == Role::Label && !n.value) {
                // Static text is read from its value.
                a.value = n.label;
            } else {
                a.label = n.label;
                if (n.value) {
                    a.value = *n.value;
                }
            }
            a.numeric = n.numeric;
            a.toggled = n.toggled;
            a.selected = n.selected;
            a.expanded = n.expanded;
            a.disabled = n.disabled;
            if (!n.disabled) {
                a.action_click = role_clickable(n.role);
                a.action_focus = n.focusable;
                a.action_increment = n.numeric.has_value()
                    && (n.role == Role::Slider || n.role == Role::SpinButton);
                a.action_set_value = a.action_increment || role_text_input(n.role);
                a.action_replace_selection = role_text_input(n.role);
            }
            tree.nodes.push_back(std::move(a));
        }
        if (children.empty()) {
            continue;
        }
        AccessNode group;
        group.id = layer.id.with("access");
        switch (layer.order) {
            case Order::Window: group.group = AccessGroup::Window; break;
            case Order::Modal: group.group = AccessGroup::Dialog; break;
            case Order::Toast: group.group = AccessGroup::Alert; break;
            case Order::Tooltip: group.group = AccessGroup::Tooltip; break;
            default: group.group = AccessGroup::Group; break;
        }
        group.rect = bounds;
        group.children = std::move(children);
        root_children.push_back(group.id);
        tree.nodes.push_back(std::move(group));
    }
    AccessNode root;
    root.id = root_id();
    root.group = AccessGroup::Window;
    root.label = tree.title;
    root.rect = screen;
    root.children = std::move(root_children);
    tree.nodes.push_back(std::move(root));
    return tree;
}

bool Context::access_requested(const Id& id, const Action& action) const {
    return std::any_of(
        access_.requests.begin(), access_.requests.end(), [&](const auto& pair) {
            return pair.first == id && pair.second == action;
        });
}

std::optional<std::string> Context::take_access_text(const Id& id) {
    const auto it = std::find_if(
        access_.requests.begin(), access_.requests.end(), [&](const auto& pair) {
            return pair.first == id && pair.second.kind == Action::Kind::SetValue;
        });
    if (it == access_.requests.end()) {
        return std::nullopt;
    }
    std::string text = std::move(it->second.text);
    access_.requests.erase(it);
    return text;
}

std::optional<double> Context::take_access_number(const Id& id) {
    const auto it = std::find_if(
        access_.requests.begin(), access_.requests.end(), [&](const auto& pair) {
            return pair.first == id && pair.second.kind == Action::Kind::SetNumber;
        });
    if (it == access_.requests.end()) {
        return std::nullopt;
    }
    const double v = it->second.number;
    access_.requests.erase(it);
    return v;
}

void Context::access_request(const Id& id, const Action& a) {
    repaint_ = true;
    switch (a.kind) {
        case Action::Kind::Focus:
            focus_ = id;
            focus_by_key_ = true;
            reveal = std::make_pair(id, std::uint8_t(3));
            break;
        case Action::Kind::Blur:
            if (focus_ == std::optional<Id>(id)) {
                focus_ = std::nullopt;
            }
            break;
        case Action::Kind::Increment:
        case Action::Kind::Decrement:
            // Steps arrive as arrow keys, which every adjustable widget
            // handles.
            focus_ = id;
            focus_by_key_ = true;
            input.keys.emplace_back(
                a.kind == Action::Kind::Increment ? Key::Right() : Key::Left(), Modifiers{});
            break;
        case Action::Kind::ReplaceSelection:
            focus_ = id;
            input.text += a.text;
            break;
        case Action::Kind::Click:
        case Action::Kind::SetValue:
        case Action::Kind::SetNumber:
            break;
    }
    access_.requests.emplace_back(id, a);
}

Rect Context::morph(const Id& key, const Id& view, const Rect& rect) {
    const std::uint64_t f = frame;
    const Morph fresh{view, SpringRect::make(rect), rect, false, f};
    Morph morph = fresh;
    const auto it = morphs_.find(key.value);
    if (it != morphs_.end() && f - it->second.seen < 1200) {
        morph = it->second;
    }
    if (morph.view != view) {
        morph.view = view;
        morph.moving = true;
    } else if (morph.moving) {
        // The view moved its place while the element travels to it, as
        // when the page scrolls. Carry the element along, so it does not
        // trail behind or drift once it seems to have arrived.
        const Vec2 carried = rect.center() - morph.target.center();
        morph.shape.center.x.value += carried.x;
        morph.shape.center.y.value += carried.y;
    }
    morph.target = rect;
    Rect shown = rect;
    if (morph.moving) {
        const Tuning center = tuning(Tuning::make(0.38f, 0.86f));
        const Tuning size = tuning(Tuning::make(0.38f, 0.94f));
        const bool springing = morph.shape.step_within(rect, center, size, dt, POINTS);
        // Done once it is a fraction of a point away and nearly still,
        // rather than when the spring has died out completely.
        const SpringRect& s = morph.shape;
        const Vec2 off_min = (s.rect().min - rect.min).abs();
        const Vec2 off_max = (s.rect().max - rect.max).abs();
        const Vec2 speed = s.center.velocity().abs().max(s.size.velocity().abs());
        morph.moving =
            springing && (std::max(off_min.x, off_min.y) > 0.25f || std::max(speed.x, speed.y) > 8.0f);
        repaint_ = true;
        if (morph.moving) {
            shown = morph.shape.rect();
        }
    } else {
        morph.shape = SpringRect::make(rect);
    }
    morph.seen = f;
    morphs_[key.value] = morph;
    return shown;
}

bool Context::is_morphing(const Id& key) const {
    const auto it = morphs_.find(key.value);
    return it != morphs_.end() && it->second.moving;
}

void Context::start_drag(const Id& source, std::any payload, const Vec2& grab, const Vec2& size) {
    drag_ = Drag{source, std::move(payload), grab, size};
    active_ = source;
    repaint_ = true;
}

std::optional<Id> Context::dragged_id() const {
    if (!drag_) return std::nullopt;
    return drag_->source;
}

std::optional<Rect> Context::drag_rect() const {
    if (!drag_ || !input.pointer) {
        return std::nullopt;
    }
    return Rect::from_min_size(*input.pointer - drag_->grab, drag_->size);
}

ImageId Context::add_image(
    std::uint32_t width,
    std::uint32_t height,
    std::vector<std::uint8_t> rgba) {
    const ImageId id(next_image_++);
    uploads_.push_back(ImageUpload{id, width, height, std::move(rgba)});
    return id;
}

void Context::remove_image(ImageId id) {
    removed_images_.push_back(id);
}

void Context::hide_window() {
    host_commands.push_back(HostCommand::hide());
}

void Context::show_window() {
    host_commands.push_back(HostCommand::show());
}

void Context::copy_text(std::string text_) {
    host_commands.push_back(HostCommand::copy(std::move(text_)));
}

Vec2 Context::measure(std::string_view text_, float size, Weight weight) {
    return text.layout(text_, TextStyle::make(size).with_weight(weight))->size;
}

void Context::toast(std::optional<Icon> icon, std::string text_) {
    toasts_.push_back(detail::ToastState(icon, std::move(text_)));
}

std::vector<detail::ToastState> Context::take_toasts() {
    return std::move(toasts_);
}

void Context::put_toasts(std::vector<detail::ToastState> toasts) {
    toasts_ = std::move(toasts);
}

bool Context::popup_open(const Id& id) const {
    const auto it = open_popups_.find(id.value);
    return it != open_popups_.end() && it->second;
}

void Context::set_popup(const Id& id, bool open) {
    open_popups_[id.value] = open;
    repaint_ = true;
}

void Context::toggle_popup(const Id& id) {
    set_popup(id, !popup_open(id));
}

bool Context::pressed_outside(const Rect& rect) const {
    return input.pressed && input.pointer && !rect.contains(*input.pointer);
}

Vec2 Context::pointer_or(const Vec2& fallback) const {
    return input.pointer ? *input.pointer : fallback;
}

void Response::on_hover_text(Ui& ui, std::string_view text) const {
    if (hovered) {
        tooltip(*ui.ctx, id, rect, text);
    }
}

}  // namespace fluido
