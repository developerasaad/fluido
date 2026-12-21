// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Public application host of the Linux platform
// (ARCHITECTURE.txt sections 5.2, 5.3 and 9.2, IMPLEMENTATION.txt section
// 12.1). One Application owns one display connection, one Wayland event
// loop, one Runtime and every native window, popup and panel surface of
// the process. run() drives the real protocol: registry globals, seat
// input, clipboard and IME adapters, preference discovery and the frame
// contract of each window's runtime surface. The same Runtime and Surface
// contracts serve the headless host; this is the native composition, not
// a second engine.

#include <memory>
#include <string>

#include <fluido/foundation/error.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/runtime/runtime.hpp>

#include "panel_surface.hpp"
#include "popup.hpp"
#include "window.hpp"

namespace fluido {

class Popup;
class PanelSurface;

// Creation options of the native application host.
struct ApplicationOptions {
    // The runtime options of the shared engine: default appearance and
    // the GPU/device preference (the application installs its own
    // on_post_wake; a caller-supplied callback is not used).
    RuntimeOptions runtime{};
    // Quit run() when the last window closes (the explicit close of every
    // window ends the run loop; false keeps running until quit()).
    bool quit_on_last_window_close = true;
    // An explicit Wayland socket; empty uses WAYLAND_DISPLAY of the
    // session (a missing display connection is a NativeFailure error).
    std::string wayland_socket;
};

// The native application host.
class Application {
public:
    FLUIDO_API static Result<std::unique_ptr<Application>> create(
        ApplicationOptions options = {});

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;
    FLUIDO_API ~Application();

    // The shared engine of every window and popup of this process.
    FLUIDO_API Runtime& runtime() noexcept;

    // The native windows of this application.
    FLUIDO_API Result<WindowId> create_window(const WindowOptions& options);
    FLUIDO_API Window* find_window(WindowId id) noexcept;

    // The native popups (xdg_popup surfaces anchored to a window or
    // another popup; the compositor's dismissal destroys them).
    FLUIDO_API Result<PopupId> create_popup(const PopupOptions& options);
    FLUIDO_API Popup* find_popup(PopupId id) noexcept;

    // The optional layer-shell panels (an explicit capability error
    // where the compositor has no zwlr_layer_shell_v1).
    FLUIDO_API Result<PanelId> create_panel(const PanelOptions& options);
    FLUIDO_API PanelSurface* find_panel(PanelId id) noexcept;

    // Runs the native event loop until quit() (or the last window closes
    // with the quit-on-last-close policy). Returns the exit code passed
    // to quit(); the display connection ending reports NativeFailure.
    FLUIDO_API Result<int> run();
    FLUIDO_API void quit(int exit_code = 0);

    // The nested implementation type is nameable for the domain's other
    // units (its definition lives in the domain's private header; no
    // implementation state crosses the public surface).
    struct Impl;

private:
    Application();
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido
