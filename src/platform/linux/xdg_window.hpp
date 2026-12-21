// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the xdg_toplevel role of one native
// window (ARCHITECTURE.txt section 9.2). The role object owns the
// xdg_surface/xdg_toplevel pair of a NativeSurface, drives the
// initial-commit/configure/ack sequence, separates requested from
// compositor-confirmed state and reports close requests with a veto.
//
// Listener lifetime: libwayland keeps a proxy listener's user-data
// pointer forever and accepts exactly one registration per proxy. This
// class is movable (created through Result), so create() does not
// register the configure listeners; the owner calls attach() at the
// final storage, before the first event-loop dispatch can deliver a
// configure.

#include <cstdint>
#include <functional>

#include "wayland_surface.hpp"

namespace fluido::linux_host {

class XdgWindow {
public:
    // Compositor-confirmed state of the toplevel.
    struct Confirmed {
        std::int32_t width = 0;  // 0: compositor-chosen size
        std::int32_t height = 0;
        bool maximized = false;
        bool fullscreen = false;
        bool resizing = false;
        bool activated = false;
        std::uint32_t serial = 0;
    };

    XdgWindow() = default;
    XdgWindow(XdgWindow&&) noexcept;
    XdgWindow& operator=(XdgWindow&&) noexcept;
    ~XdgWindow();

    // Assigns the role exactly once on the (roleless) surface and
    // performs the initial commit without a buffer; the compositor
    // answers with the first configure (delivered through the
    // application's event loop).
    [[nodiscard]] static Result<XdgWindow> create(
        WaylandDisplay& display, NativeSurface& surface,
        const std::string& title, const std::string& app_id);

    // Arms the configure/close listeners at the final storage (exactly
    // once). The owner calls this after moving the object home and
    // before any event-loop dispatch.
    void attach();

    // Applies a pending configure and acknowledges it; call exactly once
    // per delivered configure, at the point the window can resize (the
    // ack must precede the next commit). Returns the confirmed size that
    // resolves the window metrics (zero means "use the last or a
    // sensible default").
    void acknowledge_configure();

    // Requests (the compositor confirms them): each is a request, never
    // an assertion of applied state.
    void set_title(const std::string& title);
    void request_maximize(bool maximize);
    void request_fullscreen(bool fullscreen);
    void request_minimize();
    void set_min_size(std::int32_t width, std::int32_t height);
    void set_max_size(std::int32_t width, std::int32_t height);

    // Client-decorated move/resize of the window in response to the
    // pointer event carrying `serial` (the compositor's authority; no
    // invented global coordinates). The seat belongs to the pointer that
    // armed the interaction.
    void request_move(wl_seat* seat, std::uint32_t serial);
    void request_resize(wl_seat* seat, std::uint32_t serial,
                        std::uint32_t edges);

    // Server decoration negotiation: prefer client-side drawing.
    void prefer_client_decoration(WaylandDisplay& display);

    // The xdg_surface handle a child popup anchors to (a popup's parent
    // must be a configured toplevel or popup).
    xdg_surface* role_handle() const noexcept { return role_; }

    const Confirmed& confirmed() const noexcept { return confirmed_; }
    bool close_requested() const noexcept { return close_requested_; }
    void clear_close_request() { close_requested_ = false; }
    bool configure_pending() const noexcept { return configure_pending_; }
    bool activated() const noexcept { return confirmed_.activated; }

    std::function<void()> on_close_request;
    // Called with the new activation state when the compositor changes it.
    std::function<void(bool)> on_activation_changed;

private:
    friend struct XdgWindowCallbacks;
    NativeSurface* surface_ = nullptr;
    xdg_surface* role_ = nullptr;
    xdg_toplevel* toplevel_ = nullptr;
    zxdg_toplevel_decoration_v1* decoration_ = nullptr;
    Confirmed confirmed_{};
    bool configure_pending_ = false;
    std::int32_t pending_width_ = 0;
    std::int32_t pending_height_ = 0;
    bool pending_maximized_ = false;
    bool pending_fullscreen_ = false;
    bool pending_resizing_ = false;
    bool pending_activated_ = false;
    bool close_requested_ = false;
    bool listener_attached_ = false;
};

} // namespace fluido::linux_host
