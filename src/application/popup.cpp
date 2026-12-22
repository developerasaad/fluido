// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/application/popup.hpp>

#include <algorithm>
#include <utility>

#include "impl.hpp"

namespace fluido {

// The public popup handle: created with the native popup, dies with it.
struct Popup::Impl {
    Application::Impl* app = nullptr;
    PopupId id{};
};

Popup::Popup() = default;
Popup::~Popup() = default;

// --- The native registry (Application's popup entries) ------------------------

Result<PopupId> Application::Impl::create_popup(
    const PopupOptions& options) {
    // The parent must be a live window or popup of this application.
    wl_surface* parent_surface = nullptr;
    xdg_surface* parent_role = nullptr;
    NativeWindow* parent_window = nullptr;
    NativePopup* parent_popup = nullptr;
    if (options.parent.is_window()) {
        parent_window = find_window(options.parent.window);
        if (parent_window == nullptr) {
            return std::unexpected(Error(
                ErrorCode::InvalidHandle,
                "create_popup: the parent window is gone"));
        }
        parent_surface = parent_window->surface.surface();
        parent_role = parent_window->role.role_handle();
    } else if (options.parent.popup.is_valid()) {
        parent_popup = find_popup(options.parent.popup);
        if (parent_popup == nullptr) {
            return std::unexpected(Error(
                ErrorCode::InvalidHandle,
                "create_popup: the parent popup is gone"));
        }
        parent_surface = parent_popup->surface.surface();
        parent_role = parent_popup->role.role_handle();
    } else {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "create_popup: the popup needs a parent window or popup"));
    }

    auto popup = std::make_unique<NativePopup>();
    const std::uint32_t slot = ++next_popup_slot;
    popup->id = PopupId{slot, ++popup_generations[slot]};
    popup->parent = options.parent;

    Result<SurfaceId> surface = runtime->create_surface();
    if (!surface.has_value()) {
        return std::unexpected(surface.error());
    }
    popup->runtime_surface = *surface;

    // Popups are translucent surfaces: they never claim the opaque
    // region.
    Result<linux_host::NativeSurface> native =
        linux_host::NativeSurface::create(display, false);
    if (!native.has_value()) {
        (void)runtime->destroy_surface(*surface);
        return std::unexpected(native.error());
    }
    popup->surface = std::move(*native);
    // The surface listeners arm at the final storage (the unique_ptr-held
    // NativePopup).
    popup->surface.attach();
    // The fractional-scale preference of the compositor applies to
    // popups the same way (the anchor coordinates stay parent-local
    // logical units; the viewport maps the buffer).
    popup->surface.enable_fractional_scale(display);

    linux_host::XdgPopup::Anchor anchor;
    anchor.rectangle = options.anchor.rectangle;
    anchor.requested_width = options.anchor.requested_width;
    anchor.requested_height = options.anchor.requested_height;
    anchor.anchor_top = options.anchor.anchor_top;
    anchor.anchor_left = options.anchor.anchor_left;
    anchor.slide_x = options.anchor.slide_x;
    anchor.slide_y = options.anchor.slide_y;
    anchor.flip_x = options.anchor.flip_x;
    anchor.flip_y = options.anchor.flip_y;
    anchor.reactive = options.anchor.reactive;

    // A grabbing popup consumes the serial of the arming press (zero
    // before any interaction: the explicit non-grabbing popup, never a
    // fabricated input authority).
    std::uint32_t grab_serial = 0;
    SeatHost* seat = focused_seat();
    if (options.grab && seat != nullptr) {
        grab_serial = seat->seat.last_press_serial();
    }

    Result<linux_host::XdgPopup> role = linux_host::XdgPopup::create(
        display, popup->surface, parent_surface, parent_role, anchor,
        seat == nullptr ? nullptr : seat->seat.seat(), grab_serial);
    if (!role.has_value()) {
        (void)runtime->destroy_surface(*surface);
        return std::unexpected(role.error());
    }
    popup->role = std::move(*role);
    // The configure/dismissal listeners arm at the final storage too.
    popup->role.attach();

    Result<linux_host::WindowPresentation> presentation =
        linux_host::WindowPresentation::create(
            *runtime, popup->surface, false, *surface);
    if (!presentation.has_value()) {
        (void)runtime->destroy_surface(*surface);
        return std::unexpected(presentation.error());
    }
    popup->presentation = std::move(*presentation);

    if (Surface* target = runtime->find_surface(*surface)) {
        target->set_appearance(options.appearance);
    }

    // The compositor's dismissal (popup_done): the forced close, no
    // veto (ARCHITECTURE.txt section 5.3).
    popup->role.on_dismissed = [app = this, id = popup->id]() {
        app->dismiss_popup(id);
    };

    by_surface.emplace(
        popup->surface.surface(),
        SurfaceHostObject{SurfaceHostObject::Kind::Popup,
                          popup.get()});
    const PopupId id = popup->id;
    popups.push_back(std::move(popup));
    return id;
}

void Application::Impl::dismiss_popup(PopupId id) {
    const auto found = std::find_if(
        popups.begin(), popups.end(),
        [id](const std::unique_ptr<NativePopup>& popup) {
            return popup->id == id;
        });
    if (found == popups.end()) {
        return;
    }
    // Nested popups die before their parent.
    for (auto it = popups.begin(); it != popups.end();) {
        if (!(*it)->parent.is_window() &&
            (*it)->parent.popup == id) {
            dismiss_popup((*it)->id);
            it = popups.begin();
            continue;
        }
        ++it;
    }
    by_surface.erase((*found)->surface.surface());
    atspi.retract((*found)->runtime_surface);
    (void)runtime->destroy_surface((*found)->runtime_surface);
    popups.erase(found);
}

Result<PopupId> Application::create_popup(const PopupOptions& options) {
    if (impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "create_popup: no application"));
    }
    Result<PopupId> created = impl_->create_popup(options);
    if (!created.has_value()) {
        return std::unexpected(created.error());
    }
    std::unique_ptr<Popup> handle(new Popup());
    handle->impl_ = std::unique_ptr<Popup::Impl>(new Popup::Impl());
    handle->impl_->app = impl_.get();
    handle->impl_->id = *created;
    if (NativePopup* popup = impl_->find_popup(*created)) {
        popup->handle = std::move(handle);
    }
    return created;
}

Popup* Application::find_popup(PopupId id) noexcept {
    if (impl_ == nullptr) {
        return nullptr;
    }
    NativePopup* popup = impl_->find_popup(id);
    return popup == nullptr ? nullptr : popup->handle.get();
}

// --- Popup ----------------------------------------------------------------------

PopupId Popup::id() const noexcept {
    return impl_ == nullptr ? PopupId{} : impl_->id;
}

Surface* Popup::surface() noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return nullptr;
    }
    NativePopup* popup = impl_->app->find_popup(impl_->id);
    if (popup == nullptr) {
        return nullptr;
    }
    return impl_->app->runtime->find_surface(popup->runtime_surface);
}

SurfaceId Popup::surface_id() const noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return SurfaceId{};
    }
    NativePopup* popup = impl_->app->find_popup(impl_->id);
    return popup == nullptr ? SurfaceId{} : popup->runtime_surface;
}

Rect Popup::placement() const noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return Rect{};
    }
    NativePopup* popup = impl_->app->find_popup(impl_->id);
    if (popup == nullptr || !popup->role.placement().valid) {
        return Rect{};
    }
    const auto& placement = popup->role.placement();
    return Rect{
        Point{static_cast<float>(placement.x),
              static_cast<float>(placement.y)},
        Size{static_cast<float>(placement.width),
             static_cast<float>(placement.height)}};
}

Result<void> Popup::dismiss() {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "dismiss: the popup handle is "
                                    "detached"));
    }
    if (impl_->app->find_popup(impl_->id) == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle, "dismiss: the popup is gone"));
    }
    impl_->app->dismiss_popup(impl_->id);
    return {};
}

PopupParent Popup::parent() const noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return PopupParent{};
    }
    NativePopup* popup = impl_->app->find_popup(impl_->id);
    return popup == nullptr ? PopupParent{} : popup->parent;
}

} // namespace fluido
