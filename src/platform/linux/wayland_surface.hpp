// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: one native wl_surface of the process
// (ARCHITECTURE.txt section 9.2). A NativeSurface owns exactly one
// wl_surface; the role (xdg toplevel, xdg popup or layer surface) is
// assigned exactly once by the owning role object. Scale handling follows
// the negotiated path: the fractional-scale protocol where the compositor
// advertises it (preferred scale in 1/120 units) with the viewporter
// mapping the buffer to the logical extent, otherwise the integer
// preferred_buffer_scale of wl_surface v6+. Opaque and input regions are
// set from the window's alpha policy; transparent surfaces never claim
// opacity. Frame callbacks arm per presented frame.
//
// Listener lifetime: libwayland keeps the user-data pointer of a proxy
// listener forever, and a proxy accepts exactly one listener. This
// class is movable (created through Result), so the surface listener is
// NOT registered by create(); the owner calls attach() once the object
// sits at its final storage (the same contract the seat adapters follow).
// Everything armed after attach() (fractional scale, frame callbacks)
// already runs at the final address.

#include <cstdint>
#include <functional>

#include <fluido/foundation/geometry.hpp>

#include "display.hpp"

namespace fluido::linux_host {

// The resolved scale state of one surface: the effective device scale and
// the buffer extent it implies for a logical size.
struct SurfaceScaleState {
    float scale = 1.0F;          // effective device scale
    std::int32_t preferred_120 = 120; // fractional preferred (scale*120)
    bool fractional = false;    // which protocol supplied the value
    std::uint32_t epoch = 0;    // increments on every change
};

class NativeSurface {
public:
    NativeSurface() = default;
    NativeSurface(NativeSurface&&) noexcept;
    NativeSurface& operator=(NativeSurface&&) noexcept;
    ~NativeSurface();

    // Creates the wl_surface; `opaque` selects the alpha policy: an opaque
    // window sets the opaque region, a translucent one never does.
    [[nodiscard]] static Result<NativeSurface> create(WaylandDisplay& display,
                                                     bool opaque);

    // --- Role (assigned exactly once) ------------------------------------
    // The role object calls this at its own construction and destroys the
    // role object before this surface dies.
    wl_surface* surface() const noexcept { return surface_; }
    bool has_role() const noexcept { return has_role_; }
    void mark_role_assigned() { has_role_ = true; }

    // --- Regions -----------------------------------------------------------
    // The input region of the surface-local area that receives pointer
    // input; a null region (the default) accepts input everywhere.
    void set_input_region(const Rect& logical_region);
    void clear_input_region();

    // --- Scale ---------------------------------------------------------------
    // Arms the wl_surface listener at the final storage (exactly once).
    void attach();
    // Attaches the fractional scale object when the manager is advertised.
    void enable_fractional_scale(WaylandDisplay& display);
    // The compositor's confirmed logical size (from the role's configure)
    // resolves the scale epoch and the buffer extent.
    struct ResolvedExtent {
        std::uint32_t width = 0;  // buffer pixels
        std::uint32_t height = 0;
        float scale = 1.0F;
        std::uint32_t epoch = 0;
    };
    [[nodiscard]] ResolvedExtent resolve_extent(Size logical);

    // The current scale state (observed events of this surface).
    const SurfaceScaleState& scale_state() const noexcept { return scale_; }

    // --- Frame callbacks --------------------------------------------------------
    // Arms one frame callback; the ready flag is consumed by
    // take_frame_ready().
    void arm_frame_callback();
    bool frame_callback_pending() const noexcept {
        return frame_callback_ != nullptr;
    }
    bool take_frame_ready() {
        const bool ready = frame_ready_;
        frame_ready_ = false;
        return ready;
    }

    // The initial commit of the role sequence: commit without a buffer
    // (the compositor answers with configure).
    void commit_initial();

    WaylandDisplay* display() const noexcept { return display_; }

private:
    friend struct NativeSurfaceCallbacks;
    void apply_viewport(std::uint32_t width, std::uint32_t height);

    WaylandDisplay* display_ = nullptr;
    wl_surface* surface_ = nullptr;
    wp_fractional_scale_v1* fractional_ = nullptr;
    wp_viewport* viewport_ = nullptr;
    wl_callback* frame_callback_ = nullptr;
    SurfaceScaleState scale_{};
    // Confirmed logical size of the last resolve (the viewport
    // destination).
    float logical_width_ = 0.0F;
    float logical_height_ = 0.0F;
    std::uint32_t buffer_width_ = 0;
    std::uint32_t buffer_height_ = 0;
    bool opaque_ = false;
    bool has_role_ = false;
    bool frame_ready_ = false;
    bool listener_attached_ = false;
    std::int32_t preferred_buffer_scale_ = 0;
};

} // namespace fluido::linux_host
