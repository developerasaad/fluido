// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the xdg_popup role
// (ARCHITECTURE.txt section 5.3 and section 9.2). A native popup is a real
// xdg_popup on its own wl_surface: a legitimate parent, a positioner with
// anchor/gravity/constraints, an optional grab of the pointer (with the
// serial of the arming press) and the dismissal callback that restores
// focus to the logical parent.

#include <cstdint>
#include <functional>

#include "wayland_surface.hpp"

namespace fluido::linux_host {

class XdgPopup {
public:
    // The placement request of the anchor geometry (all values in the
    // parent's surface-local logical coordinates).
    struct Anchor {
        Rect rectangle{};  // anchor rectangle in the parent
        std::int32_t requested_width = 0;
        std::int32_t requested_height = 0;
        // Anchor edge of the popup against the rectangle and the gravity
        // direction it grows to; the compositor applies the same flip
        // and slide policy this pair describes.
        bool anchor_top = true;
        bool anchor_left = true;
        bool slide_x = true;
        bool slide_y = true;
        bool flip_x = true;
        bool flip_y = true;
        bool reactive = false; // reposition on parent configure
    };

    // The compositor-confirmed placement of the popup.
    struct Placement {
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::int32_t width = 0;
        std::int32_t height = 0;
        bool valid = false;
    };

    XdgPopup() = default;
    XdgPopup(XdgPopup&&) noexcept;
    XdgPopup& operator=(XdgPopup&&) noexcept;
    ~XdgPopup();

    // Assigns the popup role with the parent's surface and xdg_surface
    // (the parent must be a configured toplevel or popup). A grabbing
    // popup takes the pointer through `seat` with the serial of the
    // arming press; a zero `grab_serial` means the popup does not grab
    // (explicit, never fabricated input authority).
    [[nodiscard]] static Result<XdgPopup> create(
        WaylandDisplay& display, NativeSurface& surface,
        wl_surface* parent_wl_surface, xdg_surface* parent_role,
        const Anchor& anchor, wl_seat* seat, std::uint32_t grab_serial);

    // Arms the configure/dismissal listeners at the final storage
    // (exactly once), before the first event-loop dispatch.
    void attach();

    // Whether the compositor dismissed the popup (popup_done): the owner
    // destroys the popup and restores focus; the forced close cannot be
    // vetoed (ARCHITECTURE.txt section 5.3).
    // The xdg_surface handle a child popup anchors to.
    xdg_surface* role_handle() const noexcept { return role_; }

    bool dismissed() const noexcept { return dismissed_; }
    const Placement& placement() const noexcept { return placement_; }

    // Requests repositioning with a new anchor (reactive popups).
    void reposition(const Anchor& anchor);

    std::function<void()> on_dismissed;

private:
    friend struct XdgPopupCallbacks;
    void apply_positioner(const Anchor& anchor);

    NativeSurface* surface_ = nullptr;
    xdg_surface* role_ = nullptr;
    xdg_popup* popup_ = nullptr;
    xdg_positioner* positioner_ = nullptr;
    Anchor anchor_{};
    Placement placement_{};
    bool dismissed_ = false;
    bool listener_attached_ = false;
    std::uint32_t reposition_token_ = 0;
};

} // namespace fluido::linux_host
