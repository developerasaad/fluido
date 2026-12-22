// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private application domain header: the shared internal state of the
// native host (ARCHITECTURE.txt sections 5.2-5.3 and 9.2). application.cpp,
// window.cpp, popup.cpp and panel_surface.cpp implement the public
// classes against this one authoritative state: the display, the event
// loop, the runtime, the seats with their clipboard/drag/IME adapters,
// the native window, popup and panel registries, the typed host services
// and the AT-SPI provider. No other domain sees any of it.

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fluido/application/application.hpp>
#include <fluido/application/panel_surface.hpp>
#include <fluido/application/popup.hpp>
#include <fluido/application/window.hpp>

#include <fluido/runtime/runtime.hpp>
#include <fluido/runtime/surface.hpp>

// The platform domain is the declared lower dependency of this
// composition (the application domain consumes the native adapters
// exactly like the runtime seam consumes the ui one; relative paths keep
// the resolution inside the repository).
#include "../platform/linux/clipboard.hpp"
#include "../platform/linux/display.hpp"
#include "../platform/linux/drag_drop.hpp"
#include "../platform/linux/event_loop.hpp"
#include "../platform/linux/keyboard.hpp"
#include "../platform/linux/layer_surface.hpp"
#include "../platform/linux/preferences.hpp"
#include "../platform/linux/presentation.hpp"
#include "../platform/linux/seat.hpp"
#include "../platform/linux/text_input.hpp"
#include "../platform/linux/wayland_surface.hpp"
#include "../platform/linux/xdg_popup.hpp"
#include "../platform/linux/xdg_window.hpp"
#include "../platform/linux/atspi/adapter.hpp"

#include "../runtime/host_services.hpp"

namespace fluido {

namespace linux_host {
class WaylandEventLoop;
}

// One native window of the registry: the wl_surface, its xdg role, the
// presentation session and the borrowed runtime surface.
struct NativeWindow {
    WindowId id{};
    SurfaceId runtime_surface{};
    // Destruction order (members die in declaration order): the GPU
    // presentation session first (its resources reference the native
    // surface), then the role objects (the protocol's children before
    // the parent), then the wl_surface itself.
    std::optional<linux_host::WindowPresentation> presentation;
    linux_host::XdgWindow role;
    linux_host::NativeSurface surface;
    bool explicit_appearance = false; // the options carried a non-system one
    AppearancePreferences appearance{};
    std::function<bool()> on_close_request;
    // The scale epoch the presentation last applied (a preferred-scale
    // change without a new xdg configure must re-resolve too).
    std::uint32_t last_scale_epoch = 0;
    // The stable public handle of this window (dies with it).
    std::unique_ptr<Window> handle;
};

// One native popup (an xdg_popup on its own surface).
struct NativePopup {
    PopupId id{};
    SurfaceId runtime_surface{};
    // Destruction order (members die in declaration order): the GPU
    // presentation session first, then the xdg role (children before the
    // parent), then the wl_surface.
    std::optional<linux_host::WindowPresentation> presentation;
    linux_host::XdgPopup role;
    linux_host::NativeSurface surface;
    PopupParent parent{};
    // The placement extents the pump last applied (the unchanged
    // placement never re-applies; the presentation target stays).
    std::int32_t applied_width = -1;
    std::int32_t applied_height = -1;
    // The scale epoch the presentation last applied.
    std::uint32_t last_scale_epoch = 0;
    std::unique_ptr<Popup> handle;
};

// One native layer-shell panel.
struct NativePanel {
    PanelId id{};
    SurfaceId runtime_surface{};
    // Destruction order: the GPU presentation session, the layer role,
    // then the wl_surface.
    std::optional<linux_host::WindowPresentation> presentation;
    linux_host::LayerSurface role;
    linux_host::NativeSurface surface;
    // The scale epoch the presentation last applied.
    std::uint32_t last_scale_epoch = 0;
    std::unique_ptr<PanelSurface> handle;
};

// One seat's native services.
struct SeatHost {
    linux_host::WaylandSeat seat;
    linux_host::ClipboardChannel clipboard;
    linux_host::DragDrop drag;
    linux_host::TextInputAdapter text_input;
};

// The typed host services of the native composition: the runtime's
// clipboard/IME/semantic contract implemented over the seat adapters.
class NativeHostServices final : public HostServices {
public:
    explicit NativeHostServices(struct Application::Impl* impl)
        : impl_(impl) {}

    Result<void> request_clipboard_write(
        const ClipboardWrite& write) override;
    Result<void> request_clipboard_read(
        const ClipboardRead& read) override;
    void cancel_pending() override;
    void set_sink(HostServiceSink* sink) override { sink_ = sink; }
    Result<void> request_drag_start(const DragStart& start) override;
    void publish_ime_state(SurfaceId surface, const ImeState& state)
        override;
    void publish_semantics(SurfaceId surface,
                           const SemanticSnapshot& snapshot,
                           const SemanticDelta& delta) override;
    bool has_ime() const noexcept override;
    bool has_clipboard() const noexcept override;

    HostServiceSink* sink() const noexcept { return sink_; }

private:
    Application::Impl* impl_;
    HostServiceSink* sink_ = nullptr;
};

// The seat-event sink: input routing into the runtime surfaces and the
// keyboard focus transitions of the IME adapters.
class AppSeatEvents final : public linux_host::SeatEvents {
public:
    explicit AppSeatEvents(Application::Impl* impl) : impl_(impl) {}

    void dispatch_input(wl_surface* surface,
                        const InputEvent& event) override;
    void keyboard_focus(wl_surface* surface, bool focused) override;

private:
    Application::Impl* impl_;
};

// The registry entry of one wl_surface (the input routing table).
struct SurfaceHostObject {
    enum class Kind : std::uint8_t { Window, Popup, Panel };
    Kind kind = Kind::Window;
    void* object = nullptr;
};

} // namespace fluido

// Application::Impl is a nested member class; define it here.
namespace fluido {

struct Application::Impl {
    ApplicationOptions options;
    std::unique_ptr<Runtime> runtime;
    NativeHostServices services{this};
    AppSeatEvents seat_events{this};
    linux_host::atspi::AtspiAdapter atspi;

    linux_host::WaylandDisplay display;
    linux_host::WaylandEventLoop loop;
    // The GLib dispatch worker of the platform adapters (the AT-SPI
    // provider's served interfaces and the portal subscription
    // dispatch on its main context). Declared after the adapters so it
    // stops before them at teardown; the adapters' stop() closes their
    // connections without needing the worker.
    linux_host::GlibDispatch bus_dispatch;
    linux_host::LinuxPreferences preferences;
    std::vector<std::unique_ptr<SeatHost>> seats;

    std::vector<std::unique_ptr<NativeWindow>> windows;
    std::vector<std::unique_ptr<NativePopup>> popups;
    std::vector<std::unique_ptr<NativePanel>> panels;
    std::unordered_map<wl_surface*, SurfaceHostObject> by_surface;

    // The identity registries: monotonic slots, a generation per slot.
    std::uint32_t next_window_slot = 0;
    std::uint32_t next_popup_slot = 0;
    std::uint32_t next_panel_slot = 0;
    std::unordered_map<std::uint32_t, std::uint32_t> window_generations;
    std::unordered_map<std::uint32_t, std::uint32_t> popup_generations;
    std::unordered_map<std::uint32_t, std::uint32_t> panel_generations;

    bool quit = false;
    int exit_code = 0;

    // --- Lookups --------------------------------------------------------------
    NativeWindow* find_window(WindowId id);
    NativePopup* find_popup(PopupId id);
    NativePanel* find_panel(PanelId id);

    // The runtime surface identity and object a wl_surface drives.
    SurfaceId surface_id_of(wl_surface* surface) const;
    Surface* runtime_surface_of(wl_surface* surface);

    // The seat whose keyboard focus is one of our surfaces (or the first
    // seat with a keyboard).
    SeatHost* focused_seat();

    // The discovered preference applies to every window following the
    // system appearance.
    void apply_system_appearance(ColorAppearance appearance);

    // One iteration's maintenance (the run loop pieces).
    void pump_seats();
    void pump_native_surfaces();
    [[nodiscard]] int poll_timeout_ms() const;

    // The lifecycle bodies the public methods drive (window.cpp,
    // popup.cpp and panel_surface.cpp hold them). The create bodies
    // construct the public handles; the close bodies only retire the
    // native entries (the handles die with them).
    [[nodiscard]] Result<WindowId> create_window(
        const WindowOptions& options);
    void close_window(WindowId id);
    [[nodiscard]] Result<PopupId> create_popup(const PopupOptions& options);
    void dismiss_popup(PopupId id);
    [[nodiscard]] Result<PanelId> create_panel(const PanelOptions& options);
    void close_panel(PanelId id);

};

} // namespace fluido
