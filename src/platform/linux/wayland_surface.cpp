// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "wayland_surface.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace fluido::linux_host {

namespace {

// Buffer extent of a logical size at a fractional scale: ceil so the
// full logical area is covered (the viewport maps the buffer onto the
// logical rectangle; a shortfall would clip content).
std::uint32_t scaled_up(float logical, float scale) {
    const float scaled = logical * scale;
    const float ceiling = std::ceil(scaled - 0.001F);
    return static_cast<std::uint32_t>(
        std::max(1.0F, std::min(16384.0F, ceiling)));
}

} // namespace

struct NativeSurfaceCallbacks {
    static void frame_done(void* data, wl_callback* callback,
                           std::uint32_t time) {
        (void)time;
        NativeSurface* self = static_cast<NativeSurface*>(data);
        self->take_frame_ready();
        wl_callback_destroy(callback);
        self->frame_callback_ = nullptr;
    }

    static void preferred_scale(void* data,
                                wp_fractional_scale_v1*,
                                std::uint32_t scale_120) {
        NativeSurface* self = static_cast<NativeSurface*>(data);
        // Fractional preference wins over the integer scale of the same
        // surface: the viewport maps the buffer to the logical extent.
        self->scale_.preferred_120 = static_cast<std::int32_t>(scale_120);
        self->scale_.fractional = true;
        self->scale_.scale =
            static_cast<float>(scale_120) / 120.0F;
        self->scale_.epoch += 1;
    }

    static void enter_output(void*, wl_surface*, wl_output*) {}
    static void leave_output(void*, wl_surface*, wl_output*) {}

    static void preferred_buffer_scale(void* data, wl_surface*,
                                       std::int32_t factor) {
        NativeSurface* self = static_cast<NativeSurface*>(data);
        self->preferred_buffer_scale_ = factor;
        if (!self->scale_.fractional) {
            self->scale_.scale =
                static_cast<float>(std::max(1, factor));
            self->scale_.epoch += 1;
        }
    }

    static void preferred_buffer_transform(void*, wl_surface*,
                                           std::uint32_t) {}
};

} // namespace fluido::linux_host

// The listener structs live at file scope: libwayland keeps the pointer.
namespace {
constexpr wl_callback_listener kFrameListener{
    &fluido::linux_host::NativeSurfaceCallbacks::frame_done};
constexpr wp_fractional_scale_v1_listener kFractionalListener{
    &fluido::linux_host::NativeSurfaceCallbacks::preferred_scale};
constexpr wl_surface_listener kSurfaceListener{
    &fluido::linux_host::NativeSurfaceCallbacks::enter_output,
    &fluido::linux_host::NativeSurfaceCallbacks::leave_output,
    &fluido::linux_host::NativeSurfaceCallbacks::preferred_buffer_scale,
    &fluido::linux_host::NativeSurfaceCallbacks::preferred_buffer_transform};
} // namespace

namespace fluido::linux_host {

NativeSurface::NativeSurface(NativeSurface&& other) noexcept
    : display_(other.display_),
      surface_(other.surface_),
      fractional_(other.fractional_),
      viewport_(other.viewport_),
      frame_callback_(other.frame_callback_),
      scale_(other.scale_),
      logical_width_(other.logical_width_),
      logical_height_(other.logical_height_),
      buffer_width_(other.buffer_width_),
      buffer_height_(other.buffer_height_),
      opaque_(other.opaque_),
      has_role_(other.has_role_),
      frame_ready_(other.frame_ready_),
      listener_attached_(other.listener_attached_),
      preferred_buffer_scale_(other.preferred_buffer_scale_) {
    other.display_ = nullptr;
    other.surface_ = nullptr;
    other.fractional_ = nullptr;
    other.viewport_ = nullptr;
    other.frame_callback_ = nullptr;
    other.has_role_ = false;
    other.frame_ready_ = false;
}

NativeSurface& NativeSurface::operator=(NativeSurface&& other) noexcept {
    if (this != &other) {
        this->~NativeSurface();
        new (this) NativeSurface(std::move(other));
    }
    return *this;
}

NativeSurface::~NativeSurface() {
    if (display_ == nullptr) {
        return;
    }
    // Role objects destroyed themselves before this destructor (children
    // before the parent surface, protocol order).
    if (frame_callback_ != nullptr) {
        wl_callback_destroy(frame_callback_);
    }
    if (viewport_ != nullptr) {
        wp_viewport_destroy(viewport_);
    }
    if (fractional_ != nullptr) {
        wp_fractional_scale_v1_destroy(fractional_);
    }
    if (surface_ != nullptr) {
        wl_surface_destroy(surface_);
    }
}

Result<NativeSurface> NativeSurface::create(WaylandDisplay& display,
                                            bool opaque) {
    if (display.compositor() == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "NativeSurface::create: the display has no wl_compositor"));
    }
    NativeSurface created;
    created.display_ = &display;
    created.opaque_ = opaque;
    created.surface_ =
        wl_compositor_create_surface(display.compositor());
    if (created.surface_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "NativeSurface::create: wl_compositor_create_surface failed"));
    }
    // The surface listener is NOT armed here: libwayland keeps the
    // listener's user-data pointer for the proxy's lifetime and accepts
    // exactly one registration, so it must name the final storage.
    // attach() arms it after the owner moved this object home.

    // An opaque window declares its full area opaque; a translucent one
    // never claims opacity (the compositor blends what is behind it).
    if (opaque) {
        // Degenerate "infinite" region: an empty region list marks the
        // whole surface opaque.
        wl_region* region =
            wl_compositor_create_region(display.compositor());
        wl_surface_set_opaque_region(created.surface_, region);
        wl_region_destroy(region);
    }
    return created;
}

void NativeSurface::attach() {
    if (surface_ == nullptr || listener_attached_) {
        return;
    }
    wl_surface_add_listener(surface_, &kSurfaceListener, this);
    listener_attached_ = true;
}

void NativeSurface::set_input_region(const Rect& logical_region) {
    if (surface_ == nullptr || display_ == nullptr ||
        display_->compositor() == nullptr) {
        return;
    }
    wl_region* region = wl_compositor_create_region(display_->compositor());
    if (region == nullptr) {
        return;
    }
    const float scale = scale_.scale;
    wl_region_add(region,
                  static_cast<std::int32_t>(logical_region.left() * scale),
                  static_cast<std::int32_t>(logical_region.top() * scale),
                  static_cast<std::int32_t>(logical_region.size.width * scale),
                  static_cast<std::int32_t>(logical_region.size.height * scale));
    wl_surface_set_input_region(surface_, region);
    wl_region_destroy(region);
}

void NativeSurface::clear_input_region() {
    if (surface_ != nullptr) {
        wl_surface_set_input_region(surface_, nullptr);
    }
}

void NativeSurface::enable_fractional_scale(WaylandDisplay& display) {
    if (surface_ == nullptr) {
        return;
    }
    if (display.fractional_scale_manager() == nullptr) {
        // Honest capability: without the manager the integer
        // preferred_buffer_scale path stays authoritative.
        return;
    }
    fractional_ = wp_fractional_scale_manager_v1_get_fractional_scale(
        display.fractional_scale_manager(), surface_);
    if (fractional_ != nullptr) {
        wp_fractional_scale_v1_add_listener(fractional_,
                                             &kFractionalListener, this);
    }
}

void NativeSurface::apply_viewport(std::uint32_t width, std::uint32_t height) {
    if (display_ == nullptr) {
        return;
    }
    if (display_->viewporter() != nullptr) {
        if (viewport_ == nullptr) {
            viewport_ = wp_viewporter_get_viewport(
                display_->viewporter(), surface_);
        }
        if (viewport_ != nullptr) {
            // The viewport maps the whole buffer onto the logical
            // rectangle; input coordinates stay logical.
            wp_viewport_set_destination(
                viewport_, static_cast<std::int32_t>(logical_width_),
                static_cast<std::int32_t>(logical_height_));
        }
    } else {
        // No viewporter: the integer buffer scale applies (the buffer
        // extent was computed with the same scale).
        wl_surface_set_buffer_scale(
            surface_, std::max(1, static_cast<std::int32_t>(scale_.scale)));
    }
    (void)width;
    (void)height;
}

auto NativeSurface::resolve_extent(Size logical) -> ResolvedExtent {
    ResolvedExtent resolved;
    if (surface_ == nullptr) {
        return resolved;
    }
    logical_width_ = logical.width;
    logical_height_ = logical.height;
    resolved.scale = scale_.scale;
    resolved.epoch = scale_.epoch;
    if (display_ != nullptr && display_->viewporter() != nullptr &&
        fractional_ != nullptr) {
        // Fractional scale with the viewport mapping.
        resolved.width = scaled_up(logical.width, scale_.scale);
        resolved.height = scaled_up(logical.height, scale_.scale);
    } else {
        // Integer scale path (preferred_buffer_scale or the output scale).
        const float integer_scale =
            preferred_buffer_scale_ > 0
                ? static_cast<float>(preferred_buffer_scale_)
                : scale_.scale;
        resolved.width = scaled_up(logical.width, integer_scale);
        resolved.height = scaled_up(logical.height, integer_scale);
        resolved.scale = integer_scale;
        scale_.scale = integer_scale;
    }
    buffer_width_ = resolved.width;
    buffer_height_ = resolved.height;
    apply_viewport(resolved.width, resolved.height);
    return resolved;
}

void NativeSurface::arm_frame_callback() {
    if (surface_ == nullptr || frame_callback_ != nullptr) {
        return;
    }
    frame_ready_ = false;
    frame_callback_ = wl_surface_frame(surface_);
    if (frame_callback_ != nullptr) {
        wl_callback_add_listener(frame_callback_, &kFrameListener, this);
    }
}

void NativeSurface::commit_initial() {
    if (surface_ != nullptr) {
        wl_surface_commit(surface_);
    }
}

} // namespace fluido::linux_host
