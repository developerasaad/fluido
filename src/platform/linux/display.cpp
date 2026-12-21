// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "display.hpp"

#include <type_traits>
#include <utility>

#include <wayland-client.h>

namespace fluido::linux_host {

// The registry listener logic; a friend of WaylandDisplay so it can reach
// the Impl state from the C callbacks. The listener data is the Impl
// pointer: stable across every move of WaylandDisplay itself.
struct DisplayRegistryCallbacks {
    static void global(void* data, wl_registry* registry, std::uint32_t name,
                       const char* interface, std::uint32_t version);
    static void remove(void* data, wl_registry* registry, std::uint32_t name);
};

namespace {

// The versions this implementation was written against: the minimum of
// the compositor's advertised version and these is bound (ARCHITECTURE.txt
// section 9.2 "registry binding at supported minimum versions").
constexpr std::uint32_t kCompositorVersion = 4;
constexpr std::uint32_t kShmVersion = 1;
constexpr std::uint32_t kSeatVersion = 9;
constexpr std::uint32_t kOutputVersion = 4;
constexpr std::uint32_t kWmBaseVersion = 3;
constexpr std::uint32_t kLayerShellVersion = 4;
constexpr std::uint32_t kFractionalScaleVersion = 1;
constexpr std::uint32_t kViewporterVersion = 1;
constexpr std::uint32_t kPresentationVersion = 1;
constexpr std::uint32_t kDataDeviceManagerVersion = 3;
constexpr std::uint32_t kTextInputVersion = 1;
constexpr std::uint32_t kDecorationVersion = 1;
constexpr std::uint32_t kCursorShapeVersion = 1;

} // namespace

// The listener structs live at file scope: libwayland keeps the pointer.
constexpr wl_registry_listener kRegistryListener{
    &DisplayRegistryCallbacks::global,
    &DisplayRegistryCallbacks::remove};

// The heap state of the connection: the registry listener names this
// object, so it must outlive every move of the WaylandDisplay wrapper.
struct WaylandDisplay::Impl {
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    xdg_wm_base* wm_base = nullptr;
    zwlr_layer_shell_v1* layer_shell = nullptr;
    wp_fractional_scale_manager_v1* fractional_scale_manager = nullptr;
    wp_viewporter* viewporter = nullptr;
    wp_presentation* presentation = nullptr;
    struct wl_data_device_manager* data_device_manager = nullptr;
    struct zwp_text_input_manager_v3* text_input_manager = nullptr;
    struct zxdg_decoration_manager_v1* decoration_manager = nullptr;
    struct wp_cursor_shape_manager_v1* cursor_shape_manager = nullptr;

    std::vector<SeatGlobal> seats;
    std::vector<OutputGlobal> outputs;
    DisplayCapabilities caps{};
    std::string socket;
    bool lost = false;
    bool enumerated = false;

    ~Impl() {
        if (display == nullptr) {
            return;
        }
        // Protocol order teardown: bound globals, then the registry, then
        // the connection (children before the display).
        if (cursor_shape_manager != nullptr) {
            wp_cursor_shape_manager_v1_destroy(cursor_shape_manager);
        }
        if (decoration_manager != nullptr) {
            zxdg_decoration_manager_v1_destroy(decoration_manager);
        }
        if (text_input_manager != nullptr) {
            zwp_text_input_manager_v3_destroy(text_input_manager);
        }
        if (data_device_manager != nullptr) {
            wl_data_device_manager_destroy(data_device_manager);
        }
        if (presentation != nullptr) {
            wp_presentation_destroy(presentation);
        }
        if (viewporter != nullptr) {
            wp_viewporter_destroy(viewporter);
        }
        if (fractional_scale_manager != nullptr) {
            wp_fractional_scale_manager_v1_destroy(fractional_scale_manager);
        }
        if (layer_shell != nullptr) {
            zwlr_layer_shell_v1_destroy(layer_shell);
        }
        if (wm_base != nullptr) {
            xdg_wm_base_destroy(wm_base);
        }
        for (OutputGlobal& output : outputs) {
            if (output.output != nullptr) {
                wl_output_destroy(output.output);
            }
        }
        for (SeatGlobal& seat : seats) {
            if (seat.seat != nullptr) {
                wl_seat_destroy(seat.seat);
            }
        }
        if (shm != nullptr) {
            wl_shm_destroy(shm);
        }
        if (compositor != nullptr) {
            wl_compositor_destroy(compositor);
        }
        if (registry != nullptr) {
            wl_registry_destroy(registry);
        }
        wl_display_disconnect(display);
    }
};

void DisplayRegistryCallbacks::global(void* data, wl_registry* registry,
                                      std::uint32_t name,
                                      const char* interface,
                                      std::uint32_t version) {
    auto* state = static_cast<WaylandDisplay::Impl*>(data);
    const std::string ifname = interface;

    // Binds one global slot once, at the supported minimum version; the
    // first advertisement wins (duplicates are protocol misbehavior).
    const auto bind = [&](void** slot, const wl_interface* iface,
                          std::uint32_t supported) {
        if (*slot != nullptr) {
            return;
        }
        const std::uint32_t bound =
            version < supported ? version : supported;
        *slot = wl_registry_bind(registry, name, iface, bound);
    };

    if (ifname == "wl_compositor") {
        bind(reinterpret_cast<void**>(&state->compositor),
             &wl_compositor_interface, kCompositorVersion);
        state->caps.compositor = state->compositor != nullptr;
    } else if (ifname == "wl_shm") {
        bind(reinterpret_cast<void**>(&state->shm), &wl_shm_interface,
             kShmVersion);
        state->caps.shm = state->shm != nullptr;
    } else if (ifname == "xdg_wm_base") {
        bind(reinterpret_cast<void**>(&state->wm_base),
             &xdg_wm_base_interface, kWmBaseVersion);
        state->caps.wm_base = state->wm_base != nullptr;
    } else if (ifname == "zwlr_layer_shell_v1") {
        bind(reinterpret_cast<void**>(&state->layer_shell),
             &zwlr_layer_shell_v1_interface, kLayerShellVersion);
        state->caps.layer_shell = state->layer_shell != nullptr;
    } else if (ifname == "wp_fractional_scale_manager_v1") {
        bind(reinterpret_cast<void**>(&state->fractional_scale_manager),
             &wp_fractional_scale_manager_v1_interface,
             kFractionalScaleVersion);
        state->caps.fractional_scale =
            state->fractional_scale_manager != nullptr;
    } else if (ifname == "wp_viewporter") {
        bind(reinterpret_cast<void**>(&state->viewporter),
             &wp_viewporter_interface, kViewporterVersion);
        state->caps.viewporter = state->viewporter != nullptr;
    } else if (ifname == "wp_presentation") {
        bind(reinterpret_cast<void**>(&state->presentation),
             &wp_presentation_interface, kPresentationVersion);
        state->caps.presentation_time = state->presentation != nullptr;
    } else if (ifname == "wl_data_device_manager") {
        bind(reinterpret_cast<void**>(&state->data_device_manager),
             &wl_data_device_manager_interface, kDataDeviceManagerVersion);
        state->caps.data_device_manager =
            state->data_device_manager != nullptr;
    } else if (ifname == "zwp_text_input_manager_v3") {
        bind(reinterpret_cast<void**>(&state->text_input_manager),
             &zwp_text_input_manager_v3_interface, kTextInputVersion);
        state->caps.text_input_v3 = state->text_input_manager != nullptr;
    } else if (ifname == "zxdg_decoration_manager_v1") {
        bind(reinterpret_cast<void**>(&state->decoration_manager),
             &zxdg_decoration_manager_v1_interface, kDecorationVersion);
        state->caps.xdg_decoration = state->decoration_manager != nullptr;
    } else if (ifname == "wp_cursor_shape_manager_v1") {
        bind(reinterpret_cast<void**>(&state->cursor_shape_manager),
             &wp_cursor_shape_manager_v1_interface, kCursorShapeVersion);
        state->caps.cursor_shape = state->cursor_shape_manager != nullptr;
    } else if (ifname == "wl_seat") {
        SeatGlobal seat;
        seat.name = name;
        seat.version = version;
        const std::uint32_t bound =
            version < kSeatVersion ? version : kSeatVersion;
        seat.seat = static_cast<wl_seat*>(
            wl_registry_bind(registry, name, &wl_seat_interface, bound));
        if (seat.seat != nullptr) {
            state->seats.push_back(seat);
        }
    } else if (ifname == "wl_output") {
        OutputGlobal output;
        output.name = name;
        const std::uint32_t bound =
            version < kOutputVersion ? version : kOutputVersion;
        output.output = static_cast<wl_output*>(
            wl_registry_bind(registry, name, &wl_output_interface, bound));
        if (output.output != nullptr) {
            state->outputs.push_back(output);
        }
    }
}

void DisplayRegistryCallbacks::remove(void* data, wl_registry*,
                                      std::uint32_t name) {
    auto* state = static_cast<WaylandDisplay::Impl*>(data);
    for (SeatGlobal& seat : state->seats) {
        if (seat.name == name) {
            seat.removed = true;
        }
    }
    for (OutputGlobal& output : state->outputs) {
        if (output.name == name) {
            output.removed = true;
        }
    }
}

WaylandDisplay::WaylandDisplay() = default;

WaylandDisplay::WaylandDisplay(WaylandDisplay&& other) noexcept = default;

WaylandDisplay& WaylandDisplay::operator=(WaylandDisplay&& other) noexcept {
    if (this != &other) {
        impl_ = std::move(other.impl_);
    }
    return *this;
}

WaylandDisplay::~WaylandDisplay() = default;

Result<WaylandDisplay> WaylandDisplay::connect(const std::string& socket) {
    WaylandDisplay display;
    display.impl_ = std::make_unique<Impl>();
    Impl& state = *display.impl_;
    state.socket = socket.empty() ? "(session default)" : socket;
    state.display =
        wl_display_connect(socket.empty() ? nullptr : socket.c_str());
    if (state.display == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "WaylandDisplay::connect: no compositor at WAYLAND_DISPLAY=" +
                (socket.empty() ? std::string("(session default)")
                                : socket)));
    }
    state.registry = wl_display_get_registry(state.display);
    if (state.registry == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "WaylandDisplay::connect: wl_display_get_registry failed"));
    }
    // The registry listener names the heap Impl: the enumeration runs
    // during connect's roundtrips and later add/remove events of a
    // long-lived session still reach the live state after WaylandDisplay
    // moves into its owner's storage.
    wl_registry_add_listener(state.registry, &kRegistryListener, &state);
    // Two roundtrips: the first delivers the globals, the second the
    // bind-follow-up events (seat capabilities, output details).
    if (wl_display_roundtrip(state.display) < 0 ||
        wl_display_roundtrip(state.display) < 0 ||
        wl_display_get_error(state.display) != 0) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "WaylandDisplay::connect: the connection or the compositor "
            "raised an error during enumeration"));
    }
    state.caps.seat_count =
        static_cast<std::uint32_t>(state.seats.size());
    state.caps.output_count =
        static_cast<std::uint32_t>(state.outputs.size());
    state.enumerated = true;
    if (!state.caps.compositor || !state.caps.shm ||
        !state.caps.wm_base) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "WaylandDisplay::connect: the compositor lacks a required "
            "global (wl_compositor, wl_shm or xdg_wm_base)"));
    }
    // No seat is a legitimate but inert session: windows present, no input
    // arrives. The capability set records it; no fake seat is created.
    return display;
}

void WaylandDisplay::roundtrip() {
    if (impl_ == nullptr || impl_->display == nullptr || impl_->lost) {
        return;
    }
    if (wl_display_roundtrip(impl_->display) < 0 ||
        wl_display_get_error(impl_->display) != 0) {
        // A failed roundtrip is terminal for the connection; the owner
        // observes lost() and tears down instead of presenting into the
        // dead socket. (The wl_display proxy's listener slot belongs to
        // libwayland's internal error/delete_id handler, so an
        // application listener cannot be the source here; the documented
        // failure contract of the call itself is the honest signal.)
        impl_->lost = true;
    }
}

wl_display* WaylandDisplay::get() const noexcept {
    return impl_ == nullptr ? nullptr : impl_->display;
}
wl_compositor* WaylandDisplay::compositor() const noexcept {
    return impl_ == nullptr ? nullptr : impl_->compositor;
}
wl_shm* WaylandDisplay::shm() const noexcept {
    return impl_ == nullptr ? nullptr : impl_->shm;
}
xdg_wm_base* WaylandDisplay::wm_base() const noexcept {
    return impl_ == nullptr ? nullptr : impl_->wm_base;
}
zwlr_layer_shell_v1* WaylandDisplay::layer_shell() const noexcept {
    return impl_ == nullptr ? nullptr : impl_->layer_shell;
}
wp_fractional_scale_manager_v1*
WaylandDisplay::fractional_scale_manager() const noexcept {
    return impl_ == nullptr ? nullptr : impl_->fractional_scale_manager;
}
wp_viewporter* WaylandDisplay::viewporter() const noexcept {
    return impl_ == nullptr ? nullptr : impl_->viewporter;
}
wp_presentation* WaylandDisplay::presentation() const noexcept {
    return impl_ == nullptr ? nullptr : impl_->presentation;
}
struct wl_data_device_manager* WaylandDisplay::data_device_manager() const
    noexcept {
    return impl_ == nullptr ? nullptr : impl_->data_device_manager;
}
struct zwp_text_input_manager_v3* WaylandDisplay::text_input_manager() const
    noexcept {
    return impl_ == nullptr ? nullptr : impl_->text_input_manager;
}
struct zxdg_decoration_manager_v1* WaylandDisplay::decoration_manager() const
    noexcept {
    return impl_ == nullptr ? nullptr : impl_->decoration_manager;
}
struct wp_cursor_shape_manager_v1* WaylandDisplay::cursor_shape_manager()
    const noexcept {
    return impl_ == nullptr ? nullptr : impl_->cursor_shape_manager;
}
const DisplayCapabilities& WaylandDisplay::capabilities() const noexcept {
    static const DisplayCapabilities none{};
    return impl_ == nullptr ? none : impl_->caps;
}
const std::vector<SeatGlobal>& WaylandDisplay::seats() const noexcept {
    static const std::vector<SeatGlobal> none{};
    return impl_ == nullptr ? none : impl_->seats;
}
const std::vector<OutputGlobal>& WaylandDisplay::outputs() const noexcept {
    static const std::vector<OutputGlobal> none{};
    return impl_ == nullptr ? none : impl_->outputs;
}
bool WaylandDisplay::lost() const noexcept {
    return impl_ == nullptr || impl_->lost;
}
bool WaylandDisplay::enumerated() const noexcept {
    return impl_ != nullptr && impl_->enumerated;
}
const std::string& WaylandDisplay::socket_name() const noexcept {
    static const std::string none;
    return impl_ == nullptr ? none : impl_->socket;
}

} // namespace fluido::linux_host
