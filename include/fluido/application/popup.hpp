// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Public native popup of the application host
// (ARCHITECTURE.txt sections 5.3 and 9.2, IMPLEMENTATION.txt section
// 12.1). A Popup is a real xdg_popup on its own wl_surface: a legitimate
// parent (a Window or another Popup), an anchor rectangle in the
// parent's logical coordinates, positioning constraints, an optional
// pointer grab (with the serial of the arming press) and the compositor's
// dismissal that restores the logical parent's focus. Menu content is
// ordinary views; the native anchoring belongs to this host role.

#include <cstdint>
#include <functional>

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
class Window;
class Popup;

// Positioning constraints of a popup relative to its anchor rectangle
// (the compositor applies the same flip and slide policy).
struct PopupAnchor {
    // The anchor rectangle in the parent's surface-local logical
    // coordinates.
    Rect rectangle{};
    std::int32_t requested_width = 0;  // 0: compositor's choice
    std::int32_t requested_height = 0;
    bool anchor_top = true;
    bool anchor_left = true;
    bool slide_x = true;
    bool slide_y = true;
    bool flip_x = true;
    bool flip_y = true;
    bool reactive = false; // reposition when the parent reconfigures
};

// The parent a popup anchors to: one of the application's windows or an
// already-created popup.
struct PopupParent {
    WindowId window{};
    PopupId popup{};
    bool is_window() const noexcept { return window.is_valid(); }
};

// Creation options of one native popup.
struct PopupOptions {
    PopupParent parent{};
    PopupAnchor anchor{};
    AppearancePreferences appearance{};
    // Grab the pointer when the compositor supports it (the serial of the
    // arming press; the application captures the latest press serial at
    // creation). Without a grab the popup stays non-grabbing.
    bool grab = true;
};

// One native popup surface of the application.
class Popup {
public:
    Popup(const Popup&) = delete;
    Popup& operator=(const Popup&) = delete;
    FLUIDO_API ~Popup();

    FLUIDO_API PopupId id() const noexcept;
    FLUIDO_API Surface* surface() noexcept;
    FLUIDO_API SurfaceId surface_id() const noexcept;

    // The compositor-confirmed placement (invalid until the configure).
    FLUIDO_API Rect placement() const noexcept;

    // Dismisses the popup (destroys the native role and restores the
    // logical parent's focus; the compositor's own dismissal runs the
    // same path).
    FLUIDO_API Result<void> dismiss();

    // The parent this popup anchors to (a window or another popup).
    FLUIDO_API PopupParent parent() const noexcept;

private:
    friend class Application;
    Popup();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido
