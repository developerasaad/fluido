// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend header: the native presentation-target factory of
// ARCHITECTURE.txt section 10 ("Native platform rendering uses the internal
// target factory contract"). The platform's presentation adapter creates one
// WaylandTargetSession per native surface; the session owns the pinned
// Dawn WGPUSurface of the (role-assigned) wl_surface, validates the
// compositor's swapchain capabilities, configures it for the actual buffer
// extent, lends the acquired swapchain texture to the renderer as a borrowed
// RenderTarget and presents it back.
//
// The graphics domain consumes the native Wayland objects only as opaque
// pointers (Dawn's own WGPUSurfaceSourceWayland takes them exactly that
// way); no Wayland header or protocol type crosses this boundary, keeping
// the native protocol details in the platform domain.

#include <cstdint>
#include <memory>

#include <fluido/foundation/error.hpp>
#include <fluido/graphics/renderer.hpp>

namespace fluido::graphics::dawn_backend {

// What a session creation verified about the surface's swapchain. The
// observed values are recorded for capability reporting; an unsupported
// required combination is a creation error, never a silent fallback.
struct WaylandTargetCapabilities {
    // The composite alpha mode the configuration selected.
    bool opaque_supported = false;
    bool premultiplied_supported = false;
    // The swapchain's native format (the wl ARGB8888 order).
    TargetFormat format = TargetFormat::Bgra8SrgbEncoded;
};

class WaylandTargetSession {
public:
    // The alpha policy the window requests of the compositor.
    enum class Alpha { Opaque, Premultiplied };

    // All special members are declared here and defined in the
    // implementation unit: the Impl is private to surface_target.cpp and
    // must never be instantiated inline by another translation unit.
    WaylandTargetSession();
    WaylandTargetSession(WaylandTargetSession&&) noexcept;
    WaylandTargetSession& operator=(WaylandTargetSession&&) noexcept;
    ~WaylandTargetSession();

    // Creates the WGPUSurface of the wl_surface (the role must already be
    // assigned; the platform owns that ordering) and validates the
    // swapchain capabilities of the adapter for it. `display` and
    // `surface` are the borrowed wl_display*/wl_surface* pointers; the
    // caller keeps them alive for the session's lifetime.
    [[nodiscard]] static Result<WaylandTargetSession> create(
        Renderer& renderer, void* display, void* surface, Alpha alpha);

    // (Re)configures the swapchain for one actual buffer extent; call
    // before acquire() and after every configure-driven size change.
    // Returns the observed capabilities of the chosen configuration.
    [[nodiscard]] Result<WaylandTargetCapabilities> configure(
        std::uint32_t width, std::uint32_t height);

    // Acquires the current swapchain texture as a borrowed render target
    // lease (the lease holds only the view; present() releases the
    // texture). The lease must be passed to exactly one render before
    // present() is called; acquire() of a pending texture is an error.
    [[nodiscard]] Result<RenderTarget> acquire();

    // Presents the acquired texture. `outdated` is true when the
    // compositor rejected the present because the surface was reconfigured
    // (resize, mode change): the frame completed as Outdated and the next
    // step is a configure() with the current extents.
    struct PresentOutcome {
        bool presented = false;
        bool outdated = false;
    };
    [[nodiscard]] Result<PresentOutcome> present();

    // Releases the swapchain configuration (window close/destroy path).
    void unconfigure();

    bool is_valid() const noexcept { return impl_ != nullptr; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido::graphics::dawn_backend
