#include <fluido/input.hpp>

#include <algorithm>
#include <utility>

namespace fluido {

namespace {

/// Rust `f32::clamp`.
inline float clamp(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

}  // namespace

Input Input::make() {
    Input in;
    in.focused = true;
    in.last_press_ = -10.0;
    return in;
}

void Input::begin(const std::vector<Event>& events, double time) {
    delta = Vec2::ZERO();
    pressed = false;
    released = false;
    secondary_clicked = false;
    double_clicked = false;
    scroll = Vec2::ZERO();
    keys.clear();
    text.clear();
    if (deferred_up_) {
        deferred_up_ = false;
        released = true;
        down = false;
    }
    for (const Event& e : events) {
        std::visit(
            [&](const auto& ev) {
                using T = std::decay_t<decltype(ev)>;
                if constexpr (std::is_same_v<T, Event::PointerMoved>) {
                    if (pointer) {
                        delta += ev.pos - *pointer;
                    }
                    pointer = ev.pos;
                } else if constexpr (std::is_same_v<T, Event::PointerLeft>) {
                    if (!down) {
                        pointer = std::nullopt;
                    }
                } else if constexpr (std::is_same_v<T, Event::PointerDown>) {
                    pressed = true;
                    down = true;
                    const Vec2 p = pointer ? *pointer : vec2(-1.0f, -1.0f);
                    double_clicked =
                        time - last_press_ < 0.35 && (p - press_origin).length() < 5.0f;
                    last_press_ = double_clicked ? -10.0 : time;
                    press_origin = p;
                } else if constexpr (std::is_same_v<T, Event::PointerUp>) {
                    if (pressed) {
                        deferred_up_ = true;
                    } else {
                        released = true;
                        down = false;
                    }
                } else if constexpr (std::is_same_v<T, Event::SecondaryDown>) {
                    secondary_clicked = true;
                } else if constexpr (std::is_same_v<T, Event::Scroll>) {
                    scroll += ev.delta;
                } else if constexpr (std::is_same_v<T, Event::KeyPress>) {
                    keys.emplace_back(ev.key, modifiers);
                } else if constexpr (std::is_same_v<T, Event::Text>) {
                    text += ev.text;
                } else if constexpr (std::is_same_v<T, Event::Paste>) {
                    text += ev.text;
                } else if constexpr (std::is_same_v<T, Event::Preedit>) {
                    if (ev.text.empty()) {
                        preedit = std::nullopt;
                    } else {
                        preedit = Preedit{ev.text, ev.cursor};
                    }
                } else if constexpr (std::is_same_v<T, Event::Access>) {
                    // Routed to widgets through Context.
                } else if constexpr (std::is_same_v<T, Event::ModifiersChanged>) {
                    modifiers = ev.modifiers;
                } else if constexpr (std::is_same_v<T, Event::FocusChanged>) {
                    focused = ev.focused;
                    if (!ev.focused && down) {
                        down = false;
                        released = true;
                    }
                }
            },
            e.data);
    }
    // Shift turns a mouse wheel sideways.
    if (modifiers.shift && scroll.x == 0.0f) {
        scroll = vec2(scroll.y, 0.0f);
    }
}

bool Input::key(const Key& k) const {
    return std::any_of(keys.begin(), keys.end(), [&](const auto& pair) { return pair.first == k; });
}

bool Input::take_key(const Key& k) {
    const std::size_t n = keys.size();
    keys.erase(
        std::remove_if(
            keys.begin(),
            keys.end(),
            [&](const auto& pair) { return pair.first == k; }),
        keys.end());
    return n != keys.size();
}

}  // namespace fluido
