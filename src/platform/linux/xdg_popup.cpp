// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "xdg_popup.hpp"

#include <utility>

namespace fluido::linux_host {

struct XdgPopupCallbacks {
    static void surface_configure(void* data, xdg_surface*,
                                  std::uint32_t serial) {
        // A popup's xdg_surface configure is acknowledged immediately:
        // the placement arrives through the popup's own configure event.
        auto* self = static_cast<XdgPopup*>(data);
        if (self->role_ != nullptr) {
            xdg_surface_ack_configure(self->role_, serial);
        }
    }

    static void popup_configure(void* data, xdg_popup*, std::int32_t x,
                                std::int32_t y, std::int32_t width,
                                std::int32_t height) {
        auto* self = static_cast<XdgPopup*>(data);
        self->placement_.x = x;
        self->placement_.y = y;
        self->placement_.width = width;
        self->placement_.height = height;
        self->placement_.valid = true;
    }

    static void popup_done(void* data, xdg_popup*) {
        auto* self = static_cast<XdgPopup*>(data);
        self->dismissed_ = true;
        if (self->on_dismissed) {
            self->on_dismissed();
        }
    }

    static void popup_repositioned(void* data, xdg_popup*,
                                    std::uint32_t token) {
        auto* self = static_cast<XdgPopup*>(data);
        self->reposition_token_ = token;
    }
};

} // namespace fluido::linux_host

namespace {

constexpr xdg_surface_listener kPopupSurfaceListener{
    &fluido::linux_host::XdgPopupCallbacks::surface_configure};
constexpr xdg_popup_listener kPopupListener{
    &fluido::linux_host::XdgPopupCallbacks::popup_configure,
    &fluido::linux_host::XdgPopupCallbacks::popup_done,
    &fluido::linux_host::XdgPopupCallbacks::popup_repositioned};

} // namespace

namespace fluido::linux_host {

XdgPopup::XdgPopup(XdgPopup&& other) noexcept
    : surface_(other.surface_),
      role_(other.role_),
      popup_(other.popup_),
      positioner_(other.positioner_),
      anchor_(other.anchor_),
      placement_(other.placement_),
      dismissed_(other.dismissed_),
      listener_attached_(other.listener_attached_),
      reposition_token_(other.reposition_token_) {
    on_dismissed = std::move(other.on_dismissed);
    other.surface_ = nullptr;
    other.role_ = nullptr;
    other.popup_ = nullptr;
    other.positioner_ = nullptr;
    other.dismissed_ = false;
    other.listener_attached_ = false;
}

XdgPopup& XdgPopup::operator=(XdgPopup&& other) noexcept {
    if (this != &other) {
        this->~XdgPopup();
        new (this) XdgPopup(std::move(other));
    }
    return *this;
}

XdgPopup::~XdgPopup() {
    if (popup_ != nullptr) {
        xdg_popup_destroy(popup_);
    }
    if (role_ != nullptr) {
        xdg_surface_destroy(role_);
    }
    if (positioner_ != nullptr) {
        xdg_positioner_destroy(positioner_);
    }
}

void XdgPopup::apply_positioner(const Anchor& anchor) {
    if (positioner_ == nullptr) {
        return;
    }
    // The anchor rectangle is in the parent's surface-local space; the
    // edges and gravity select the side; constraints carry the same
    // flip/slide policy the design's placement resolution uses.
    const Rect& r = anchor.rectangle;
    xdg_positioner_set_anchor_rect(
        positioner_, static_cast<std::int32_t>(r.origin.x),
        static_cast<std::int32_t>(r.origin.y),
        static_cast<std::int32_t>(r.size.width),
        static_cast<std::int32_t>(r.size.height));
    std::uint32_t anchor_edge = 0;
    if (anchor.anchor_top) {
        anchor_edge |= XDG_POSITIONER_ANCHOR_TOP;
    } else {
        anchor_edge |= XDG_POSITIONER_ANCHOR_BOTTOM;
    }
    if (anchor.anchor_left) {
        anchor_edge |= XDG_POSITIONER_ANCHOR_LEFT;
    } else {
        anchor_edge |= XDG_POSITIONER_ANCHOR_RIGHT;
    }
    xdg_positioner_set_anchor(positioner_, anchor_edge);
    std::uint32_t gravity = 0;
    if (anchor.anchor_top) {
        gravity |= XDG_POSITIONER_GRAVITY_BOTTOM;
    } else {
        gravity |= XDG_POSITIONER_GRAVITY_TOP;
    }
    if (anchor.anchor_left) {
        gravity |= XDG_POSITIONER_GRAVITY_RIGHT;
    } else {
        gravity |= XDG_POSITIONER_GRAVITY_LEFT;
    }
    xdg_positioner_set_gravity(positioner_, gravity);
    if (anchor.requested_width > 0 && anchor.requested_height > 0) {
        xdg_positioner_set_size(positioner_, anchor.requested_width,
                                anchor.requested_height);
    }
    std::uint32_t constraint = XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_NONE;
    if (anchor.slide_x) {
        constraint |= XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X;
    }
    if (anchor.slide_y) {
        constraint |= XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y;
    }
    if (anchor.flip_x) {
        constraint |= XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X;
    }
    if (anchor.flip_y) {
        constraint |= XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y;
    }
    xdg_positioner_set_constraint_adjustment(positioner_, constraint);
    if (anchor.reactive) {
        xdg_positioner_set_reactive(positioner_);
    }
}

Result<XdgPopup> XdgPopup::create(WaylandDisplay& display,
                                  NativeSurface& surface,
                                  wl_surface* parent_wl_surface,
                                  xdg_surface* parent_role,
                                  const Anchor& anchor, wl_seat* seat,
                                  std::uint32_t grab_serial) {
    if (display.wm_base() == nullptr) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "XdgPopup::create: the compositor has no xdg_wm_base"));
    }
    if (parent_wl_surface == nullptr || parent_role == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "XdgPopup::create: a legitimate parent surface and role are "
            "required"));
    }
    if (surface.has_role()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "XdgPopup::create: the surface already carries a role"));
    }

    XdgPopup created;
    created.surface_ = &surface;
    created.anchor_ = anchor;
    created.positioner_ = xdg_wm_base_create_positioner(display.wm_base());
    if (created.positioner_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "XdgPopup::create: positioner creation failed"));
    }
    created.apply_positioner(anchor);

    created.role_ =
        xdg_wm_base_get_xdg_surface(display.wm_base(), surface.surface());
    if (created.role_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "XdgPopup::create: xdg_surface creation failed"));
    }
    // The configure/dismissal listeners are armed by attach() at the
    // final storage: libwayland keeps the user-data pointer for the
    // proxy lifetime and accepts exactly one registration, so create()
    // must not name this stack-local object.
    created.popup_ =
        xdg_surface_get_popup(created.role_, parent_role, created.positioner_);
    if (created.popup_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "XdgPopup::create: xdg_surface_get_popup failed"));
    }
    surface.mark_role_assigned();

    // A grabbing popup takes the pointer with the arming press's serial;
    // a zero serial means the popup does not grab (explicit, not
    // fabricated input authority).
    if (grab_serial != 0 && seat != nullptr) {
        xdg_popup_grab(created.popup_, seat, grab_serial);
    }

    // The initial commit carries the role; the compositor configures the
    // placement.
    surface.commit_initial();
    (void)parent_wl_surface;
    return created;
}

void XdgPopup::attach() {
    if (listener_attached_ || role_ == nullptr) {
        return;
    }
    xdg_surface_add_listener(role_, &kPopupSurfaceListener, this);
    if (popup_ != nullptr) {
        xdg_popup_add_listener(popup_, &kPopupListener, this);
    }
    listener_attached_ = true;
}

void XdgPopup::reposition(const Anchor& anchor) {
    if (popup_ == nullptr || positioner_ == nullptr) {
        return;
    }
    anchor_ = anchor;
    apply_positioner(anchor);
    // The token travels with the request; the repositioned event carries
    // it back when the compositor applied the placement.
    xdg_popup_reposition(popup_, positioner_, reposition_token_ + 1);
}

} // namespace fluido::linux_host
