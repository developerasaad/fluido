// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "layer_surface.hpp"

#include <utility>

namespace fluido::linux_host {

struct LayerSurfaceCallbacks {
    static void configure(void* data, zwlr_layer_surface_v1*,
                          std::uint32_t serial, std::uint32_t width,
                          std::uint32_t height) {
        auto* self = static_cast<LayerSurface*>(data);
        self->pending_width_ = static_cast<std::int32_t>(width);
        self->pending_height_ = static_cast<std::int32_t>(height);
        self->confirmed_.serial = serial;
        self->configure_pending_ = true;
    }

    static void closed(void* data, zwlr_layer_surface_v1*) {
        auto* self = static_cast<LayerSurface*>(data);
        self->closed_ = true;
        if (self->on_closed) {
            self->on_closed();
        }
    }
};

} // namespace fluido::linux_host

namespace {

constexpr zwlr_layer_surface_v1_listener kLayerListener{
    &fluido::linux_host::LayerSurfaceCallbacks::configure,
    &fluido::linux_host::LayerSurfaceCallbacks::closed};

} // namespace

namespace fluido::linux_host {

LayerSurface::LayerSurface(LayerSurface&& other) noexcept
    : surface_(other.surface_),
      role_(other.role_),
      confirmed_(other.confirmed_),
      configure_pending_(other.configure_pending_),
      pending_width_(other.pending_width_),
      pending_height_(other.pending_height_),
      closed_(other.closed_),
      listener_attached_(other.listener_attached_) {
    on_closed = std::move(other.on_closed);
    other.surface_ = nullptr;
    other.role_ = nullptr;
    other.configure_pending_ = false;
    other.closed_ = false;
    other.listener_attached_ = false;
}

LayerSurface& LayerSurface::operator=(LayerSurface&& other) noexcept {
    if (this != &other) {
        this->~LayerSurface();
        new (this) LayerSurface(std::move(other));
    }
    return *this;
}

LayerSurface::~LayerSurface() {
    if (role_ != nullptr) {
        zwlr_layer_surface_v1_destroy(role_);
    }
}

Result<LayerSurface> LayerSurface::create(WaylandDisplay& display,
                                          NativeSurface& surface,
                                          wl_output* output,
                                          const Placement& placement) {
    if (display.layer_shell() == nullptr) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "LayerSurface::create: the compositor does not advertise "
            "zwlr_layer_shell_v1; the panel role is unavailable here"));
    }
    if (surface.has_role()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "LayerSurface::create: the surface already carries a role"));
    }

    LayerSurface created;
    created.surface_ = &surface;
    created.role_ = zwlr_layer_shell_v1_get_layer_surface(
        display.layer_shell(), surface.surface(), output,
        static_cast<std::uint32_t>(placement.layer),
        placement.namespace_tag.empty() ? "fluido-panel"
                                         : placement.namespace_tag.c_str());
    if (created.role_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "LayerSurface::create: get_layer_surface failed"));
    }
    // The configure/closed listeners are armed by attach() at the final
    // storage: libwayland keeps the user-data pointer for the proxy
    // lifetime and accepts exactly one registration, so create() must
    // not name this stack-local object.

    std::uint32_t anchor = 0; // no edges anchored yet
    if (placement.anchor_top) {
        anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP;
    }
    if (placement.anchor_bottom) {
        anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
    }
    if (placement.anchor_left) {
        anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT;
    }
    if (placement.anchor_right) {
        anchor |= ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
    }
    zwlr_layer_surface_v1_set_anchor(created.role_, anchor);
    zwlr_layer_surface_v1_set_margin(created.role_, placement.margin_top,
                                     placement.margin_right,
                                     placement.margin_bottom,
                                     placement.margin_left);
    if (placement.requested_width > 0 || placement.requested_height > 0) {
        zwlr_layer_surface_v1_set_size(
            created.role_, placement.requested_width > 0
                               ? placement.requested_width
                               : 0,
            placement.requested_height > 0 ? placement.requested_height : 0);
    }
    // Exclusive zone: -1 asks the compositor to derive it from the
    // anchored edges (the documented convention of the request).
    zwlr_layer_surface_v1_set_exclusive_zone(
        created.role_, placement.exclusive_zone);
    zwlr_layer_surface_v1_set_keyboard_interactivity(
        created.role_, static_cast<std::uint32_t>(placement.keyboard));

    surface.mark_role_assigned();
    // The initial commit carries the role; the compositor configures the
    // placement.
    surface.commit_initial();
    return created;
}

void LayerSurface::attach() {
    if (listener_attached_ || role_ == nullptr) {
        return;
    }
    zwlr_layer_surface_v1_add_listener(role_, &kLayerListener, this);
    listener_attached_ = true;
}

void LayerSurface::acknowledge_configure() {
    if (!configure_pending_ || role_ == nullptr) {
        return;
    }
    confirmed_.width = pending_width_;
    confirmed_.height = pending_height_;
    confirmed_.valid = true;
    zwlr_layer_surface_v1_ack_configure(role_, confirmed_.serial);
    configure_pending_ = false;
}

} // namespace fluido::linux_host
