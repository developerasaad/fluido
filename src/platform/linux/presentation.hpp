// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the presentation adapter of one native
// window (ARCHITECTURE.txt sections 9.1-9.2). One adapter owns the Dawn
// Wayland target session of a role-assigned NativeSurface and drives the
// frame flow: configure resolves the surface metrics (logical size,
// buffer extent, scale epoch), the compositor's frame callbacks gate
// submission, prepare/render/present run the runtime's frame contract and
// an idle window presents nothing. Resizes reconfigure the session; an
// outdated acquisition completes the frame as Outdated and keeps the
// damage.

#include <cstdint>
#include <functional>

#include <fluido/runtime/runtime.hpp>
#include <fluido/runtime/surface.hpp>

#include "../../graphics/dawn/surface_target.hpp"

#include "wayland_surface.hpp"

namespace fluido::linux_host {

// The presentation-target factory's capability record (the graphics seam
// type).
using graphics::dawn_backend::WaylandTargetCapabilities;

class WindowPresentation {
public:
    WindowPresentation() = default;
    WindowPresentation(WindowPresentation&&) noexcept;
    WindowPresentation& operator=(WindowPresentation&&) noexcept;
    ~WindowPresentation();

    // Creates the target session of the role-assigned surface; the alpha
    // policy selects the compositor's composite alpha mode and `id` is
    // the runtime surface this window drives.
    [[nodiscard]] static Result<WindowPresentation> create(
        Runtime& runtime, NativeSurface& surface, bool opaque,
        SurfaceId id);

    // Applies a compositor-confirmed configure: acknowledges nothing here
    // (the role object owns the ack) but resolves the metrics epoch of
    // the runtime surface and reconfigures the swapchain when the buffer
    // extent changed. `epoch_out` receives the metrics epoch applied.
    [[nodiscard]] Result<void> apply_configure(Size logical,
                                              std::uint32_t& epoch_out);

    // One frame of the window: prepares (idle windows prepare nothing
    // unless forced), acquires the swapchain texture, renders, presents
    // and completes exactly once. Returns the outcome the host records;
    // Outdated means "reconfigure and try again".
    struct FrameOutcome {
        bool rendered = false;
        bool idle = false;
        bool outdated = false;
    };
    [[nodiscard]] Result<FrameOutcome> render_frame(bool force);

    // Arms the compositor frame callback of the next presented frame; the
    // ready flag paces the next render (the event loop polls it).
    void arm_frame_callback();
    bool take_frame_ready() { return surface_->take_frame_ready(); }

    // The presentation session's observed capabilities (recorded for the
    // capability report).
    const WaylandTargetCapabilities& capabilities() const noexcept {
        return capabilities_;
    }
    bool is_valid() const noexcept { return impl_ != nullptr; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    NativeSurface* surface_ = nullptr;
    WaylandTargetCapabilities capabilities_{};
    std::uint32_t buffer_width_ = 0;
    std::uint32_t buffer_height_ = 0;
    bool configured_ = false;
};

} // namespace fluido::linux_host
