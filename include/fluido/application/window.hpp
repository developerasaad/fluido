// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Public native window of the application host
// (ARCHITECTURE.txt sections 5.2 and 5.3, IMPLEMENTATION.txt section
// 12.1). A Window wraps exactly one xdg_toplevel surface and borrows one
// runtime Surface: requested state (maximize, fullscreen, move, resize)
// stays distinct from the compositor-confirmed state that arrives as
// configure events; close can be vetoed by the consumer while a forced
// native destruction cannot.

#include <functional>
#include <string>

#include <fluido/appearance/preferences.hpp>
#include <fluido/foundation/error.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/foundation/time.hpp>
#include <fluido/runtime/surface.hpp>

#ifndef FLUIDO_API
#define FLUIDO_API [[gnu::visibility("default")]]
#endif

namespace fluido {

class Application;

// Alpha policy of the native window's presentation (opaque windows
// declare the opaque region; translucent ones never do).
enum class WindowAlpha {
    Opaque,
    Translucent,
};

// Creation options of one native window.
struct WindowOptions {
    // The initial requested logical size (the compositor confirms the
    // actual size; a zero extent defers to the compositor's choice).
    Size size{800.0F, 600.0F};
    Size min_size{};
    Size max_size{};
    std::string title = "Fluido";
    std::string app_id = "fluido.application";
    WindowAlpha alpha = WindowAlpha::Opaque;
    AppearancePreferences appearance{};
    // Show the window at creation (the initial commit and the configure
    // cycle still run through the event loop; false creates a hidden
    // window until show()).
    bool visible = true;
    // The consumer's close veto: return false to refuse a normal close
    // request (a forced native destruction cannot be vetoed). Runs on
    // the owner thread; null closes unconditionally.
    std::function<bool()> on_close_request;
};

// One native top-level window of the application.
class Window {
public:
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    FLUIDO_API ~Window();

    // The identity of this window (generation-scoped; checked lookup).
    FLUIDO_API WindowId id() const noexcept;

    // The borrowed runtime surface of this window (owner-thread
    // borrow; null when this handle is detached or its window is gone).
    FLUIDO_API Surface* surface() noexcept;
    FLUIDO_API SurfaceId surface_id() const noexcept;

    // --- Presentation state -------------------------------------------------
    // The compositor-confirmed logical size (invalid until the first
    // configure; requested sizes never masquerade as confirmed ones).
    FLUIDO_API Size confirmed_size() const noexcept;
    FLUIDO_API bool is_activated() const noexcept;
    FLUIDO_API bool is_maximized() const noexcept;
    FLUIDO_API bool is_fullscreen() const noexcept;

    // --- Requests (the compositor confirms them) ---------------------------
    FLUIDO_API Result<void> show();
    FLUIDO_API Result<void> hide();
    // Requests closing: the on_close_request consumer can veto a normal
    // request; returns Cancelled when the consumer refused.
    FLUIDO_API Result<void> close();
    FLUIDO_API void set_title(const std::string& title);
    FLUIDO_API void request_maximize(bool maximize);
    FLUIDO_API void request_fullscreen(bool fullscreen);
    FLUIDO_API void request_minimize();
    FLUIDO_API Result<void> request_resize(Size logical);
    // Client-decorated interactive move/resize: the compositor requires
    // the serial of an arming pointer event; a request without a live
    // interaction returns Unsupported (no invented coordinates).
    FLUIDO_API Result<void> request_move();
    FLUIDO_API Result<void> request_resize_edges(std::uint32_t edges);

private:
    friend class Application;
    Window();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido
