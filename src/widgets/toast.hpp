// Toasts: short messages at the top of the window. Port of
// widgets/toast.rs; internal to the library (driven by Context::end_frame).

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <fluido/animation.hpp>
#include <fluido/icon.hpp>

namespace fluido {

class Context;

namespace detail {

struct ToastState {
    std::optional<Icon> icon;
    std::string text;
    std::optional<double> born;
    Spring t;
    Spring y;
    std::uint64_t key = 0;

    ToastState() = default;
    ToastState(std::optional<Icon> icon_, std::string text_)
        : icon(icon_), text(std::move(text_)), t(Spring::make(0.0f)) {}
};

/// Draws and advances the toast queue; called from Context::end_frame.
void show_toasts(Context& ctx);

}  // namespace detail

}  // namespace fluido
