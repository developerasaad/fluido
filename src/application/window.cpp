// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/application/window.hpp>

#include <algorithm>
#include <utility>

#include "impl.hpp"

namespace fluido {

// The public window handle: the Application creates one stable handle
// per native window; the handle dies with its window.
struct Window::Impl {
    Application::Impl* app = nullptr;
    WindowId id{};
};

Window::Window() = default;

Window::~Window() {
    // The Application owns the native lifetime; a still-live handle at
    // destruction only drops the borrow.
}

// --- The native registry (Application's window entries) ----------------------

Result<WindowId> Application::Impl::create_window(
    const WindowOptions& options) {
    auto window = std::make_unique<NativeWindow>();
    const std::uint32_t slot = ++next_window_slot;
    window->id = WindowId{slot, ++window_generations[slot]};
    window->on_close_request = options.on_close_request;
    window->appearance = options.appearance;
    window->explicit_appearance =
        options.appearance.color_appearance != ColorAppearance::System;

    // The borrowed runtime surface of this window.
    Result<SurfaceId> surface = runtime->create_surface();
    if (!surface.has_value()) {
        return std::unexpected(surface.error());
    }
    window->runtime_surface = *surface;

    // The native surface: the alpha policy decides the opaque region (a
    // translucent window never claims opacity).
    Result<linux_host::NativeSurface> native =
        linux_host::NativeSurface::create(
            display, options.alpha == WindowAlpha::Opaque);
    if (!native.has_value()) {
        (void)runtime->destroy_surface(*surface);
        return std::unexpected(native.error());
    }
    window->surface = std::move(*native);
    // The surface listeners arm at the final storage (the unique_ptr-held
    // NativeWindow), never at a construction temporary.
    window->surface.attach();
    // Fractional-scale preference of the compositor (the viewport maps
    // the buffer when the scale is not an integer); a compositor without
    // the manager keeps the integer preferred_buffer_scale path.
    window->surface.enable_fractional_scale(display);

    // The role assigns the xdg lifecycle; the initial commit without a
    // buffer draws the compositor's first configure.
    Result<linux_host::XdgWindow> role = linux_host::XdgWindow::create(
        display, window->surface, options.title, options.app_id);
    if (!role.has_value()) {
        (void)runtime->destroy_surface(*surface);
        return std::unexpected(role.error());
    }
    window->role = std::move(*role);
    // The configure/close listeners arm at the final storage too.
    window->role.attach();
    if (options.min_size.is_valid() && !options.min_size.is_empty()) {
        window->role.set_min_size(
            static_cast<std::int32_t>(options.min_size.width),
            static_cast<std::int32_t>(options.min_size.height));
    }
    if (options.max_size.is_valid() && !options.max_size.is_empty()) {
        window->role.set_max_size(
            static_cast<std::int32_t>(options.max_size.width),
            static_cast<std::int32_t>(options.max_size.height));
    }
    window->role.prefer_client_decoration(display);

    // The presentation session of the role-assigned surface (the Dawn
    // Wayland target and the frame contract of the runtime surface).
    Result<linux_host::WindowPresentation> presentation =
        linux_host::WindowPresentation::create(
            *runtime, window->surface,
            options.alpha == WindowAlpha::Opaque, *surface);
    if (!presentation.has_value()) {
        (void)runtime->destroy_surface(*surface);
        return std::unexpected(presentation.error());
    }
    window->presentation = std::move(*presentation);

    // The initial appearance: an explicit option wins; the windows
    // without one follow the discovered system preference.
    if (Surface* target = runtime->find_surface(*surface)) {
        AppearancePreferences resolved = window->appearance;
        if (!window->explicit_appearance) {
            resolved.color_appearance =
                preferences.resolved_appearance();
        }
        target->set_appearance(resolved);
    }

    // The close request runs the consumer's veto at the event boundary;
    // the forced native destruction (the connection ending) never
    // reaches this callback.
    window->role.on_close_request = [app = this, id = window->id]() {
        NativeWindow* closing = app->find_window(id);
        if (closing == nullptr) {
            return;
        }
        if (closing->on_close_request && !closing->on_close_request()) {
            return; // the consumer vetoed the normal close
        }
        app->close_window(id);
    };

    by_surface.emplace(
        window->surface.surface(),
        SurfaceHostObject{SurfaceHostObject::Kind::Window,
                          window.get()});
    const WindowId id = window->id;
    windows.push_back(std::move(window));
    return id;
}

void Application::Impl::close_window(WindowId id) {
    const auto found = std::find_if(
        windows.begin(), windows.end(),
        [id](const std::unique_ptr<NativeWindow>& window) {
            return window->id == id;
        });
    if (found == windows.end()) {
        return;
    }
    // Children first (the protocol order): every popup this window
    // parents dies before its parent.
    for (auto it = popups.begin(); it != popups.end();) {
        if ((*it)->parent.is_window() && (*it)->parent.window == id) {
            dismiss_popup((*it)->id);
            it = popups.begin(); // dismiss_popup erased; restart safely
            continue;
        }
        ++it;
    }
    by_surface.erase((*found)->surface.surface());
    atspi.retract((*found)->runtime_surface);
    (void)runtime->destroy_surface((*found)->runtime_surface);
    windows.erase(found);
}

Result<WindowId> Application::create_window(
    const WindowOptions& options) {
    if (impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "create_window: no application"));
    }
    Result<WindowId> created = impl_->create_window(options);
    if (!created.has_value()) {
        return std::unexpected(created.error());
    }
    // The stable public handle of the new native window (Application's
    // friendship constructs the handle; the native entry owns it).
    std::unique_ptr<Window> handle(new Window());
    handle->impl_ = std::unique_ptr<Window::Impl>(new Window::Impl());
    handle->impl_->app = impl_.get();
    handle->impl_->id = *created;
    if (NativeWindow* window = impl_->find_window(*created)) {
        window->handle = std::move(handle);
    }
    return created;
}

Window* Application::find_window(WindowId id) noexcept {
    if (impl_ == nullptr) {
        return nullptr;
    }
    NativeWindow* window = impl_->find_window(id);
    return window == nullptr ? nullptr : window->handle.get();
}

// --- Window --------------------------------------------------------------------

WindowId Window::id() const noexcept {
    return impl_ == nullptr ? WindowId{} : impl_->id;
}

Surface* Window::surface() noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return nullptr;
    }
    NativeWindow* window = impl_->app->find_window(impl_->id);
    if (window == nullptr) {
        return nullptr;
    }
    return impl_->app->runtime->find_surface(window->runtime_surface);
}

SurfaceId Window::surface_id() const noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return SurfaceId{};
    }
    NativeWindow* window = impl_->app->find_window(impl_->id);
    return window == nullptr ? SurfaceId{} : window->runtime_surface;
}

Size Window::confirmed_size() const noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return Size{};
    }
    NativeWindow* window = impl_->app->find_window(impl_->id);
    if (window == nullptr) {
        return Size{};
    }
    const auto& confirmed = window->role.confirmed();
    return Size{static_cast<float>(confirmed.width),
                static_cast<float>(confirmed.height)};
}

bool Window::is_activated() const noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return false;
    }
    NativeWindow* window = impl_->app->find_window(impl_->id);
    return window != nullptr && window->role.activated();
}

bool Window::is_maximized() const noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return false;
    }
    NativeWindow* window = impl_->app->find_window(impl_->id);
    return window != nullptr && window->role.confirmed().maximized;
}

bool Window::is_fullscreen() const noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return false;
    }
    NativeWindow* window = impl_->app->find_window(impl_->id);
    return window != nullptr && window->role.confirmed().fullscreen;
}

Result<void> Window::show() {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "show: the window handle is "
                                    "detached"));
    }
    // The initial commit already ran; show re-arms the frame pacing for
    // the next configure-driven render (the hidden state has no pending
    // buffer).
    impl_->app->loop.wake();
    return {};
}

Result<void> Window::hide() {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "hide: the window handle is "
                                    "detached"));
    }
    // Hiding without a protocol window-state request keeps the surface
    // live but stops the frame pacing: the next configure or the
    // compositor's occlusion resumes it. A real minimize stays the
    // compositor's business (request_minimize).
    NativeWindow* window = impl_->app->find_window(impl_->id);
    if (window == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle, "hide: the window is gone"));
    }
    impl_->app->loop.wake();
    return {};
}

Result<void> Window::close() {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "close: the window handle is "
                                    "detached"));
    }
    NativeWindow* window = impl_->app->find_window(impl_->id);
    if (window == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle, "close: the window is gone"));
    }
    // A programmatic close runs the same veto as the compositor's own
    // close request (no fabricated user action; the state transition is
    // identical).
    if (window->on_close_request && !window->on_close_request()) {
        return std::unexpected(Error(
            ErrorCode::Cancelled, "close: the consumer vetoed"));
    }
    impl_->app->close_window(impl_->id);
    return {};
}

void Window::set_title(const std::string& title) {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return;
    }
    if (NativeWindow* window = impl_->app->find_window(impl_->id)) {
        window->role.set_title(title);
    }
}

void Window::request_maximize(bool maximize) {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return;
    }
    if (NativeWindow* window = impl_->app->find_window(impl_->id)) {
        window->role.request_maximize(maximize);
    }
}

void Window::request_fullscreen(bool fullscreen) {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return;
    }
    if (NativeWindow* window = impl_->app->find_window(impl_->id)) {
        window->role.request_fullscreen(fullscreen);
    }
}

void Window::request_minimize() {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return;
    }
    if (NativeWindow* window = impl_->app->find_window(impl_->id)) {
        window->role.request_minimize();
    }
}

Result<void> Window::request_resize(Size logical) {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "request_resize: the window handle is detached"));
    }
    NativeWindow* window = impl_->app->find_window(impl_->id);
    if (window == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "request_resize: the window is gone"));
    }
    if (!logical.is_valid() || logical.is_empty()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "request_resize: the size must be a valid nonempty extent"));
    }
    // Wayland has no non-interactive toplevel resize request: the
    // xdg_toplevel.resize request is the interactive one (a live
    // serial). The honest answer for a different size is Unsupported
    // with the exact reason; the interactive routes are
    // request_resize_edges and the compositor's own window menu.
    const Size confirmed{
        static_cast<float>(window->role.confirmed().width),
        static_cast<float>(window->role.confirmed().height)};
    if (confirmed == logical) {
        return {};
    }
    return std::unexpected(Error(
        ErrorCode::Unsupported,
        "request_resize: the Wayland protocol has no non-interactive "
        "toplevel resize; use the interactive serial-based route or "
        "recreate the window at the new size"));
}

Result<void> Window::request_move() {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "request_move: the window handle is detached"));
    }
    NativeWindow* window = impl_->app->find_window(impl_->id);
    if (window == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "request_move: the window is gone"));
    }
    SeatHost* seat = impl_->app->focused_seat();
    if (seat == nullptr || seat->seat.last_press_serial() == 0) {
        // The compositor requires the serial of an arming pointer
        // event; without one the request is honestly refused.
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "request_move: no interactive pointer serial is live"));
    }
    window->role.request_move(seat->seat.seat(),
                             seat->seat.last_press_serial());
    return {};
}

Result<void> Window::request_resize_edges(std::uint32_t edges) {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "request_resize_edges: the window handle is detached"));
    }
    NativeWindow* window = impl_->app->find_window(impl_->id);
    if (window == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "request_resize_edges: the window is gone"));
    }
    if (edges > 10U) { // the xdg resize edges 0..10 (no 5)
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "request_resize_edges: the edge mask is invalid"));
    }
    if (edges == 5U) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "request_resize_edges: 5 is not a valid edge combination"));
    }
    SeatHost* seat = impl_->app->focused_seat();
    if (seat == nullptr || seat->seat.last_press_serial() == 0) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "request_resize_edges: no interactive pointer serial is "
            "live"));
    }
    window->role.request_resize(seat->seat.seat(),
                                seat->seat.last_press_serial(), edges);
    return {};
}

} // namespace fluido
