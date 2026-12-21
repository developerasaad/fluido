// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Public layer-shell panel surface of the application host
// (ARCHITECTURE.txt sections 5.3 and 9.2, IMPLEMENTATION.txt section
// 12.1). A PanelSurface is the optional zwlr_layer_surface_v1 role: it
// exists only where the compositor advertises the layer-shell protocol
// (an explicit capability error otherwise), with real anchor, margins,
// exclusive zone, layer, output and keyboard semantics. It is not a
// dock and owns no desktop policy.

#include <cstdint>
#include <string>

#include <fluido/appearance/preferences.hpp>
#include <fluido/foundation/error.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/runtime/surface.hpp>

#ifndef FLUIDO_API
#define FLUIDO_API [[gnu::visibility("default")]]
#endif

namespace fluido {

class Application;

// The compositor layer of the panel.
enum class PanelLayer : std::uint32_t {
    Background,
    Bottom,
    Top,
    Overlay,
};

// Keyboard interactivity the panel requests.
enum class PanelKeyboard : std::uint32_t {
    None,
    Exclusive,
    OnDemand,
};

// The placement request of one panel.
struct PanelOptions {
    PanelLayer layer = PanelLayer::Top;
    bool anchor_top = false;
    bool anchor_bottom = true;
    bool anchor_left = true;
    bool anchor_right = true;
    std::int32_t margin_top = 0;
    std::int32_t margin_bottom = 0;
    std::int32_t margin_left = 0;
    std::int32_t margin_right = 0;
    std::int32_t requested_width = 0;  // 0: the anchored edges determine it
    std::int32_t requested_height = 40;
    // -1: the exclusive zone follows the anchored edges; >= 0: the fixed
    // zone the compositor reserves.
    std::int32_t exclusive_zone = -1;
    PanelKeyboard keyboard = PanelKeyboard::None;
    // The layer namespace the compositor reports in diagnostic tools.
    std::string namespace_tag = "fluido.panel";
    AppearancePreferences appearance{};
};

// One native layer-shell panel surface.
class PanelSurface {
public:
    PanelSurface(const PanelSurface&) = delete;
    PanelSurface& operator=(const PanelSurface&) = delete;
    FLUIDO_API ~PanelSurface();

    FLUIDO_API PanelId id() const noexcept;
    FLUIDO_API Surface* surface() noexcept;
    FLUIDO_API SurfaceId surface_id() const noexcept;

    // The compositor-confirmed logical size (invalid until the configure).
    FLUIDO_API Size confirmed_size() const noexcept;

    // Closes the panel (the layer surface dies; no desktop policy).
    FLUIDO_API Result<void> close();

private:
    friend class Application;
    PanelSurface();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido
