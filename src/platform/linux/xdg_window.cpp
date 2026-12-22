// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "xdg_window.hpp"

#include <utility>

namespace fluido::linux_host {

namespace {

// The client-established extent of a "the client chooses" dimension
// (xdg_toplevel's zero width/height): the window resolves its own
// concrete size, the same fallback for both axes.
constexpr std::int32_t kFallbackExtent = 800;

void wm_base_ping(void*, xdg_wm_base* base, std::uint32_t serial) {
    // The documented ping/pong keepalive: answering is mandatory.
    xdg_wm_base_pong(base, serial);
}

} // namespace

struct XdgWindowCallbacks {
    static void ping(void* data, xdg_wm_base* base, std::uint32_t serial) {
        (void)data;
        wm_base_ping(nullptr, base, serial);
    }

    static void surface_configure(void* data, xdg_surface* role,
                                  std::uint32_t serial) {
        auto* self = static_cast<XdgWindow*>(data);
        // Record the pending configure; the owner acknowledges it when the
        // window can resize (acknowledge_configure).
        self->configure_pending_ = true;
        self->confirmed_.serial = serial;
        (void)role;
    }

    static void toplevel_configure(void* data, xdg_toplevel*,
                                   std::int32_t width, std::int32_t height,
                                   wl_array* states) {
        auto* self = static_cast<XdgWindow*>(data);
        self->pending_width_ = width;
        self->pending_height_ = height;
        self->pending_maximized_ = false;
        self->pending_fullscreen_ = false;
        self->pending_resizing_ = false;
        self->pending_activated_ = false;
        const std::uint32_t* entries =
            static_cast<const std::uint32_t*>(states->data);
        const std::size_t count = states->size / sizeof(std::uint32_t);
        for (std::size_t i = 0; i < count; ++i) {
            switch (entries[i]) {
            case XDG_TOPLEVEL_STATE_MAXIMIZED:
                self->pending_maximized_ = true;
                break;
            case XDG_TOPLEVEL_STATE_FULLSCREEN:
                self->pending_fullscreen_ = true;
                break;
            case XDG_TOPLEVEL_STATE_RESIZING:
                self->pending_resizing_ = true;
                break;
            case XDG_TOPLEVEL_STATE_ACTIVATED:
                self->pending_activated_ = true;
                break;
            default:
                break;
            }
        }
    }

    static void toplevel_close(void* data, xdg_toplevel*) {
        auto* self = static_cast<XdgWindow*>(data);
        self->close_requested_ = true;
        if (self->on_close_request) {
            self->on_close_request();
        }
    }

    static void decoration_configure(void* data,
                                     zxdg_toplevel_decoration_v1* decoration,
                                     std::uint32_t mode) {
        (void)data;
        (void)decoration;
        (void)mode; // server decoration mode recorded, not acted on here
    }
};

} // namespace fluido::linux_host

namespace {

constexpr xdg_wm_base_listener kWmBaseListener{
    &fluido::linux_host::XdgWindowCallbacks::ping};
constexpr xdg_surface_listener kXdgSurfaceListener{
    &fluido::linux_host::XdgWindowCallbacks::surface_configure};
constexpr xdg_toplevel_listener kToplevelListener{
    &fluido::linux_host::XdgWindowCallbacks::toplevel_configure,
    &fluido::linux_host::XdgWindowCallbacks::toplevel_close};
constexpr zxdg_toplevel_decoration_v1_listener kDecorationListener{
    &fluido::linux_host::XdgWindowCallbacks::decoration_configure};

} // namespace

namespace fluido::linux_host {

XdgWindow::XdgWindow(XdgWindow&& other) noexcept
    : surface_(other.surface_),
      role_(other.role_),
      toplevel_(other.toplevel_),
      decoration_(other.decoration_),
      confirmed_(other.confirmed_),
      configure_pending_(other.configure_pending_),
      pending_width_(other.pending_width_),
      pending_height_(other.pending_height_),
      pending_maximized_(other.pending_maximized_),
      pending_fullscreen_(other.pending_fullscreen_),
      pending_resizing_(other.pending_resizing_),
      pending_activated_(other.pending_activated_),
      close_requested_(other.close_requested_),
      listener_attached_(other.listener_attached_),
      on_close_request(std::move(other.on_close_request)),
      on_activation_changed(std::move(other.on_activation_changed)) {
    other.surface_ = nullptr;
    other.role_ = nullptr;
    other.toplevel_ = nullptr;
    other.decoration_ = nullptr;
    other.configure_pending_ = false;
    other.close_requested_ = false;
    other.listener_attached_ = false;
}

XdgWindow& XdgWindow::operator=(XdgWindow&& other) noexcept {
    if (this != &other) {
        this->~XdgWindow();
        new (this) XdgWindow(std::move(other));
    }
    return *this;
}

XdgWindow::~XdgWindow() {
    // Role objects die before the wl_surface (protocol order: children
    // before the parent).
    if (decoration_ != nullptr) {
        zxdg_toplevel_decoration_v1_destroy(decoration_);
    }
    if (toplevel_ != nullptr) {
        xdg_toplevel_destroy(toplevel_);
    }
    if (role_ != nullptr) {
        xdg_surface_destroy(role_);
    }
}

Result<XdgWindow> XdgWindow::create(WaylandDisplay& display,
                                    NativeSurface& surface,
                                    const std::string& title,
                                    const std::string& app_id) {
    if (display.wm_base() == nullptr) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "XdgWindow::create: the compositor has no xdg_wm_base"));
    }
    if (surface.has_role()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "XdgWindow::create: the surface already carries a role"));
    }
    // The xdg_wm_base ping listener is process-global state of the
    // display; attaching it repeatedly with new user data would lose the
    // first binding, so the ping keeps a null data pointer.
    static bool ping_installed = false;
    if (!ping_installed) {
        xdg_wm_base_add_listener(display.wm_base(), &kWmBaseListener,
                                 nullptr);
        ping_installed = true;
    }

    XdgWindow window;
    window.surface_ = &surface;
    window.role_ =
        xdg_wm_base_get_xdg_surface(display.wm_base(), surface.surface());
    if (window.role_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "XdgWindow::create: xdg_wm_base_get_xdg_surface failed"));
    }
    // The configure listeners are armed by attach() at the final
    // storage: libwayland keeps the user-data pointer for the proxy
    // lifetime and accepts exactly one registration, so create() must
    // not name this stack-local object.
    window.toplevel_ = xdg_surface_get_toplevel(window.role_);
    if (window.toplevel_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "XdgWindow::create: xdg_surface_get_toplevel failed"));
    }
    if (!title.empty()) {
        xdg_toplevel_set_title(window.toplevel_, title.c_str());
    }
    if (!app_id.empty()) {
        xdg_toplevel_set_app_id(window.toplevel_, app_id.c_str());
    }
    surface.mark_role_assigned();

    // Initial commit without a buffer; the first configure follows.
    surface.commit_initial();
    return window;
}

void XdgWindow::attach() {
    if (listener_attached_ || role_ == nullptr) {
        return;
    }
    xdg_surface_add_listener(role_, &kXdgSurfaceListener, this);
    if (toplevel_ != nullptr) {
        xdg_toplevel_add_listener(toplevel_, &kToplevelListener, this);
    }
    listener_attached_ = true;
}

void XdgWindow::acknowledge_configure() {
    if (!configure_pending_ || role_ == nullptr) {
        return;
    }
    // Zero extents mean "the client chooses that dimension": the
    // confirmed state keeps the last concrete value, or the fallback the
    // window itself established when no value was ever confirmed. The
    // resolved logical size is what the pump publishes and presents; a
    // lingering zero dimension would acknowledge invalid state.
    if (pending_width_ > 0) {
        confirmed_.width = pending_width_;
    } else if (confirmed_.width <= 0) {
        confirmed_.width = kFallbackExtent;
    }
    if (pending_height_ > 0) {
        confirmed_.height = pending_height_;
    } else if (confirmed_.height <= 0) {
        confirmed_.height = kFallbackExtent;
    }
    confirmed_.maximized = pending_maximized_;
    confirmed_.fullscreen = pending_fullscreen_;
    confirmed_.resizing = pending_resizing_;
    const bool was_activated = confirmed_.activated;
    confirmed_.activated = pending_activated_;
    xdg_surface_ack_configure(role_, confirmed_.serial);
    configure_pending_ = false;
    if (confirmed_.activated != was_activated && on_activation_changed) {
        on_activation_changed(confirmed_.activated);
    }
}

void XdgWindow::set_title(const std::string& title) {
    if (toplevel_ != nullptr && !title.empty()) {
        xdg_toplevel_set_title(toplevel_, title.c_str());
    }
}

void XdgWindow::request_maximize(bool maximize) {
    if (toplevel_ == nullptr) {
        return;
    }
    if (maximize) {
        xdg_toplevel_set_maximized(toplevel_);
    } else {
        xdg_toplevel_unset_maximized(toplevel_);
    }
}

void XdgWindow::request_fullscreen(bool fullscreen) {
    if (toplevel_ == nullptr) {
        return;
    }
    if (fullscreen) {
        xdg_toplevel_set_fullscreen(toplevel_, nullptr);
    } else {
        xdg_toplevel_unset_fullscreen(toplevel_);
    }
}

void XdgWindow::request_minimize() {
    if (toplevel_ != nullptr) {
        xdg_toplevel_set_minimized(toplevel_);
    }
}

void XdgWindow::set_min_size(std::int32_t width, std::int32_t height) {
    if (toplevel_ != nullptr) {
        xdg_toplevel_set_min_size(toplevel_, width, height);
    }
}

void XdgWindow::set_max_size(std::int32_t width, std::int32_t height) {
    if (toplevel_ != nullptr) {
        xdg_toplevel_set_max_size(toplevel_, width, height);
    }
}

void XdgWindow::request_move(wl_seat* seat, std::uint32_t serial) {
    if (toplevel_ == nullptr || seat == nullptr) {
        return;
    }
    // Compositor-delegated move of the interactive drag: the serial must
    // come from the pointer event that armed it (never fabricated).
    xdg_toplevel_move(toplevel_, seat, serial);
}

void XdgWindow::request_resize(wl_seat* seat, std::uint32_t serial,
                               std::uint32_t edges) {
    if (toplevel_ == nullptr || seat == nullptr) {
        return;
    }
    xdg_toplevel_resize(toplevel_, seat, serial, edges);
}

void XdgWindow::prefer_client_decoration(WaylandDisplay& display) {
    if (decoration_ != nullptr || toplevel_ == nullptr) {
        return;
    }
    if (display.decoration_manager() == nullptr) {
        // No decoration manager: the compositor's own policy applies; no
        // invented decoration protocol is used.
        return;
    }
    decoration_ = zxdg_decoration_manager_v1_get_toplevel_decoration(
        display.decoration_manager(), toplevel_);
    if (decoration_ != nullptr) {
        zxdg_toplevel_decoration_v1_add_listener(decoration_,
                                                  &kDecorationListener, this);
        zxdg_toplevel_decoration_v1_set_mode(
            decoration_, ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
    }
}

} // namespace fluido::linux_host
