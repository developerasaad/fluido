// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the zwlr_layer_surface_v1 role of a
// panel (ARCHITECTURE.txt section 5.3 and section 9.2). Layer shell is
// optional: the role exists only where the compositor advertises
// zwlr_layer_shell_v1, and the capability error is explicit otherwise.
// It is not a dock or a desktop shell; anchor, margins, exclusive zone
// and keyboard interactivity are the host's capability contract.

#include <cstdint>
#include <functional>

#include "wayland_surface.hpp"

namespace fluido::linux_host {

class LayerSurface {
public:
    enum class Layer : std::uint32_t {
        Background = ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
        Bottom = ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM,
        Top = ZWLR_LAYER_SHELL_V1_LAYER_TOP,
        Overlay = ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY,
    };

    enum class Keyboard : std::uint32_t {
        None = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE,
        Exclusive = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE,
        OnDemand = ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_ON_DEMAND,
    };

    // The placement request of the panel.
    struct Placement {
        Layer layer = Layer::Top;
        bool anchor_top = false;
        bool anchor_bottom = false;
        bool anchor_left = false;
        bool anchor_right = false;
        std::int32_t margin_top = 0;
        std::int32_t margin_bottom = 0;
        std::int32_t margin_left = 0;
        std::int32_t margin_right = 0;
        std::int32_t requested_width = 0; // 0: edges determine the width
        std::int32_t requested_height = 0;
        std::int32_t exclusive_zone = -1; // -1: auto from anchors
        Keyboard keyboard = Keyboard::None;
        std::string namespace_tag;
    };

    // The compositor-confirmed configure of the layer surface.
    struct Confirmed {
        std::int32_t width = 0;
        std::int32_t height = 0;
        std::uint32_t serial = 0;
        bool valid = false;
    };

    LayerSurface() = default;
    LayerSurface(LayerSurface&&) noexcept;
    LayerSurface& operator=(LayerSurface&&) noexcept;
    ~LayerSurface();

    [[nodiscard]] static Result<LayerSurface> create(
        WaylandDisplay& display, NativeSurface& surface, wl_output* output,
        const Placement& placement);

    // Arms the configure/closed listeners at the final storage (exactly
    // once), before the first event-loop dispatch.
    void attach();

    // Applies the pending configure and acknowledges it (the compositor
    // serial ack precedes the next commit); call exactly once per
    // delivered configure.
    void acknowledge_configure();
    bool configure_pending() const noexcept { return configure_pending_; }
    const Confirmed& confirmed() const noexcept { return confirmed_; }
    bool closed() const noexcept { return closed_; }

    std::function<void()> on_closed;

private:
    friend struct LayerSurfaceCallbacks;
    NativeSurface* surface_ = nullptr;
    zwlr_layer_surface_v1* role_ = nullptr;
    Confirmed confirmed_{};
    bool configure_pending_ = false;
    std::int32_t pending_width_ = 0;
    std::int32_t pending_height_ = 0;
    bool closed_ = false;
    bool listener_attached_ = false;
};

} // namespace fluido::linux_host
