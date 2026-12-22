// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/application/panel_surface.hpp>

#include <algorithm>
#include <utility>

#include "impl.hpp"

namespace fluido {

// The public panel handle: created with the native panel, dies with it.
struct PanelSurface::Impl {
    Application::Impl* app = nullptr;
    PanelId id{};
};

PanelSurface::PanelSurface() = default;
PanelSurface::~PanelSurface() = default;

// --- The native registry (Application's panel entries) -------------------------

Result<PanelId> Application::Impl::create_panel(
    const PanelOptions& options) {
    // Layer shell is optional: only where the compositor advertises
    // zwlr_layer_shell_v1 (an explicit capability error otherwise; no
    // xdg-window workaround at invented global coordinates).
    if (display.layer_shell() == nullptr) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "create_panel: the compositor has no zwlr_layer_shell_v1 "
            "(no panel capability)"));
    }

    auto panel = std::make_unique<NativePanel>();
    const std::uint32_t slot = ++next_panel_slot;
    panel->id = PanelId{slot, ++panel_generations[slot]};

    Result<SurfaceId> surface = runtime->create_surface();
    if (!surface.has_value()) {
        return std::unexpected(surface.error());
    }
    panel->runtime_surface = *surface;

    // Panels are translucent surfaces by default (a floating panel
    // never claims opacity over the desktop).
    Result<linux_host::NativeSurface> native =
        linux_host::NativeSurface::create(display, false);
    if (!native.has_value()) {
        (void)runtime->destroy_surface(*surface);
        return std::unexpected(native.error());
    }
    panel->surface = std::move(*native);
    // The surface listeners arm at the final storage (the unique_ptr-held
    // NativePanel).
    panel->surface.attach();
    // The fractional-scale preference applies to the panel's buffer the
    // same way as the windows (the layer-shell logical extent maps
    // through the viewport).
    panel->surface.enable_fractional_scale(display);

    linux_host::LayerSurface::Placement placement;
    switch (options.layer) {
    case PanelLayer::Background:
        placement.layer = linux_host::LayerSurface::Layer::Background;
        break;
    case PanelLayer::Bottom:
        placement.layer = linux_host::LayerSurface::Layer::Bottom;
        break;
    case PanelLayer::Top:
        placement.layer = linux_host::LayerSurface::Layer::Top;
        break;
    case PanelLayer::Overlay:
        placement.layer = linux_host::LayerSurface::Layer::Overlay;
        break;
    }
    placement.anchor_top = options.anchor_top;
    placement.anchor_bottom = options.anchor_bottom;
    placement.anchor_left = options.anchor_left;
    placement.anchor_right = options.anchor_right;
    placement.margin_top = options.margin_top;
    placement.margin_bottom = options.margin_bottom;
    placement.margin_left = options.margin_left;
    placement.margin_right = options.margin_right;
    placement.requested_width = options.requested_width;
    placement.requested_height = options.requested_height;
    placement.exclusive_zone = options.exclusive_zone;
    switch (options.keyboard) {
    case PanelKeyboard::None:
        placement.keyboard =
            linux_host::LayerSurface::Keyboard::None;
        break;
    case PanelKeyboard::Exclusive:
        placement.keyboard =
            linux_host::LayerSurface::Keyboard::Exclusive;
        break;
    case PanelKeyboard::OnDemand:
        placement.keyboard =
            linux_host::LayerSurface::Keyboard::OnDemand;
        break;
    }
    placement.namespace_tag = options.namespace_tag;

    // The layer shell chooses the output when none is given (the first
    // output of the session, or the compositor's default).
    wl_output* output = nullptr;
    if (!display.outputs().empty() &&
        !display.outputs().front().removed) {
        output = display.outputs().front().output;
    }

    Result<linux_host::LayerSurface> role =
        linux_host::LayerSurface::create(display, panel->surface, output,
                                         placement);
    if (!role.has_value()) {
        (void)runtime->destroy_surface(*surface);
        return std::unexpected(role.error());
    }
    panel->role = std::move(*role);
    // The configure/closed listeners arm at the final storage too.
    panel->role.attach();

    Result<linux_host::WindowPresentation> presentation =
        linux_host::WindowPresentation::create(
            *runtime, panel->surface, false, *surface);
    if (!presentation.has_value()) {
        (void)runtime->destroy_surface(*surface);
        return std::unexpected(presentation.error());
    }
    panel->presentation = std::move(*presentation);

    if (Surface* target = runtime->find_surface(*surface)) {
        target->set_appearance(options.appearance);
    }

    // The compositor's close of the layer surface ends the panel (no
    // desktop policy follows it).
    panel->role.on_closed = [app = this, id = panel->id]() {
        app->close_panel(id);
    };

    by_surface.emplace(
        panel->surface.surface(),
        SurfaceHostObject{SurfaceHostObject::Kind::Panel,
                          panel.get()});
    const PanelId id = panel->id;
    panels.push_back(std::move(panel));
    return id;
}

void Application::Impl::close_panel(PanelId id) {
    const auto found = std::find_if(
        panels.begin(), panels.end(),
        [id](const std::unique_ptr<NativePanel>& panel) {
            return panel->id == id;
        });
    if (found == panels.end()) {
        return;
    }
    by_surface.erase((*found)->surface.surface());
    atspi.retract((*found)->runtime_surface);
    (void)runtime->destroy_surface((*found)->runtime_surface);
    panels.erase(found);
}

Result<PanelId> Application::create_panel(const PanelOptions& options) {
    if (impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "create_panel: no application"));
    }
    Result<PanelId> created = impl_->create_panel(options);
    if (!created.has_value()) {
        return std::unexpected(created.error());
    }
    std::unique_ptr<PanelSurface> handle(new PanelSurface());
    handle->impl_ =
        std::unique_ptr<PanelSurface::Impl>(new PanelSurface::Impl());
    handle->impl_->app = impl_.get();
    handle->impl_->id = *created;
    if (NativePanel* panel = impl_->find_panel(*created)) {
        panel->handle = std::move(handle);
    }
    return created;
}

PanelSurface* Application::find_panel(PanelId id) noexcept {
    if (impl_ == nullptr) {
        return nullptr;
    }
    NativePanel* panel = impl_->find_panel(id);
    return panel == nullptr ? nullptr : panel->handle.get();
}

// --- PanelSurface ----------------------------------------------------------------

PanelId PanelSurface::id() const noexcept {
    return impl_ == nullptr ? PanelId{} : impl_->id;
}

Surface* PanelSurface::surface() noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return nullptr;
    }
    NativePanel* panel = impl_->app->find_panel(impl_->id);
    if (panel == nullptr) {
        return nullptr;
    }
    return impl_->app->runtime->find_surface(panel->runtime_surface);
}

SurfaceId PanelSurface::surface_id() const noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return SurfaceId{};
    }
    NativePanel* panel = impl_->app->find_panel(impl_->id);
    return panel == nullptr ? SurfaceId{} : panel->runtime_surface;
}

Size PanelSurface::confirmed_size() const noexcept {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return Size{};
    }
    NativePanel* panel = impl_->app->find_panel(impl_->id);
    if (panel == nullptr || !panel->role.confirmed().valid) {
        return Size{};
    }
    return Size{static_cast<float>(panel->role.confirmed().width),
                static_cast<float>(panel->role.confirmed().height)};
}

Result<void> PanelSurface::close() {
    if (impl_ == nullptr || impl_->app == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "close: the panel handle is detached"));
    }
    if (impl_->app->find_panel(impl_->id) == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle, "close: the panel is gone"));
    }
    impl_->app->close_panel(impl_->id);
    return {};
}

} // namespace fluido
