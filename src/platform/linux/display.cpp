// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "display.hpp"

#include <type_traits>

#include <wayland-client.h>

namespace fluido::linux_host {

// The registry/display listener logic; a friend of WaylandDisplay so it
// can reach the private binding state from the C callbacks.
struct DisplayRegistryCallbacks {
    static void global(void* data, wl_registry* registry, std::uint32_t name,
                       const char* interface, std::uint32_t version);
    static void remove(void* data, wl_registry* registry, std::uint32_t name);
    static void error(void* data, wl_display* display, void* object,
                      std::uint32_t code, const char* message);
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

void DisplayRegistryCallbacks::global(void* data, wl_registry* registry,
                                     std::uint32_t name, const char* interface,
                                     std::uint32_t version) {
    auto* display = static_cast<WaylandDisplay*>(data);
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
        bind(reinterpret_cast<void**>(&display->compositor_),
             &wl_compositor_interface, kCompositorVersion);
        display->caps_.compositor = display->compositor_ != nullptr;
    } else if (ifname == "wl_shm") {
        bind(reinterpret_cast<void**>(&display->shm_), &wl_shm_interface,
             kShmVersion);
        display->caps_.shm = display->shm_ != nullptr;
    } else if (ifname == "xdg_wm_base") {
        bind(reinterpret_cast<void**>(&display->wm_base_),
             &xdg_wm_base_interface, kWmBaseVersion);
        display->caps_.wm_base = display->wm_base_ != nullptr;
    } else if (ifname == "zwlr_layer_shell_v1") {
        bind(reinterpret_cast<void**>(&display->layer_shell_),
             &zwlr_layer_shell_v1_interface, kLayerShellVersion);
        display->caps_.layer_shell = display->layer_shell_ != nullptr;
    } else if (ifname == "wp_fractional_scale_manager_v1") {
        bind(reinterpret_cast<void**>(&display->fractional_scale_manager_),
             &wp_fractional_scale_manager_v1_interface,
             kFractionalScaleVersion);
        display->caps_.fractional_scale =
            display->fractional_scale_manager_ != nullptr;
    } else if (ifname == "wp_viewporter") {
        bind(reinterpret_cast<void**>(&display->viewporter_),
             &wp_viewporter_interface, kViewporterVersion);
        display->caps_.viewporter = display->viewporter_ != nullptr;
    } else if (ifname == "wp_presentation") {
        bind(reinterpret_cast<void**>(&display->presentation_),
             &wp_presentation_interface, kPresentationVersion);
        display->caps_.presentation_time = display->presentation_ != nullptr;
    } else if (ifname == "wl_data_device_manager") {
        bind(reinterpret_cast<void**>(&display->data_device_manager_),
             &wl_data_device_manager_interface, kDataDeviceManagerVersion);
        display->caps_.data_device_manager =
            display->data_device_manager_ != nullptr;
    } else if (ifname == "zwp_text_input_manager_v3") {
        bind(reinterpret_cast<void**>(&display->text_input_manager_),
             &zwp_text_input_manager_v3_interface, kTextInputVersion);
        display->caps_.text_input_v3 = display->text_input_manager_ != nullptr;
    } else if (ifname == "zxdg_decoration_manager_v1") {
        bind(reinterpret_cast<void**>(&display->decoration_manager_),
             &zxdg_decoration_manager_v1_interface, kDecorationVersion);
        display->caps_.xdg_decoration = display->decoration_manager_ != nullptr;
    } else if (ifname == "wp_cursor_shape_manager_v1") {
        bind(reinterpret_cast<void**>(&display->cursor_shape_manager_),
             &wp_cursor_shape_manager_v1_interface, kCursorShapeVersion);
        display->caps_.cursor_shape = display->cursor_shape_manager_ != nullptr;
    } else if (ifname == "wl_seat") {
        SeatGlobal seat;
        seat.name = name;
        seat.version = version;
        const std::uint32_t bound =
            version < kSeatVersion ? version : kSeatVersion;
        seat.seat = static_cast<wl_seat*>(
            wl_registry_bind(registry, name, &wl_seat_interface, bound));
        if (seat.seat != nullptr) {
            display->seats_.push_back(seat);
        }
    } else if (ifname == "wl_output") {
        OutputGlobal output;
        output.name = name;
        const std::uint32_t bound =
            version < kOutputVersion ? version : kOutputVersion;
        output.output = static_cast<wl_output*>(
            wl_registry_bind(registry, name, &wl_output_interface, bound));
        if (output.output != nullptr) {
            display->outputs_.push_back(output);
        }
    }
}

void DisplayRegistryCallbacks::remove(void* data, wl_registry*,
                                     std::uint32_t name) {
    auto* display = static_cast<WaylandDisplay*>(data);
    for (SeatGlobal& seat : display->seats_) {
        if (seat.name == name) {
            seat.removed = true;
        }
    }
    for (OutputGlobal& output : display->outputs_) {
        if (output.name == name) {
            output.removed = true;
        }
    }
}

void DisplayRegistryCallbacks::error(void* data, wl_display*, void*,
                                    std::uint32_t, const char*) {
    // The protocol error is unrecoverable for this connection; the owner
    // tears down instead of presenting further frames.
    static_cast<WaylandDisplay*>(data)->lost_ = true;
}

// The listener structs live at file scope: libwayland keeps the pointer.
constexpr wl_registry_listener kRegistryListener{
    &DisplayRegistryCallbacks::global, &DisplayRegistryCallbacks::remove};
constexpr wl_display_listener kDisplayListener{
    &DisplayRegistryCallbacks::error, nullptr};

WaylandDisplay::WaylandDisplay(WaylandDisplay&& other) noexcept
    : display_(other.display_),
      registry_(other.registry_),
      compositor_(other.compositor_),
      shm_(other.shm_),
      wm_base_(other.wm_base_),
      layer_shell_(other.layer_shell_),
      fractional_scale_manager_(other.fractional_scale_manager_),
      viewporter_(other.viewporter_),
      presentation_(other.presentation_),
      data_device_manager_(other.data_device_manager_),
      text_input_manager_(other.text_input_manager_),
      decoration_manager_(other.decoration_manager_),
      cursor_shape_manager_(other.cursor_shape_manager_),
      seats_(std::move(other.seats_)),
      outputs_(std::move(other.outputs_)),
      caps_(other.caps_),
      socket_(std::move(other.socket_)),
      lost_(other.lost_),
      enumerated_(other.enumerated_) {
    other.display_ = nullptr;
    other.registry_ = nullptr;
    other.compositor_ = nullptr;
    other.shm_ = nullptr;
    other.wm_base_ = nullptr;
    other.layer_shell_ = nullptr;
    other.fractional_scale_manager_ = nullptr;
    other.viewporter_ = nullptr;
    other.presentation_ = nullptr;
    other.data_device_manager_ = nullptr;
    other.text_input_manager_ = nullptr;
    other.decoration_manager_ = nullptr;
    other.cursor_shape_manager_ = nullptr;
    other.seats_.clear();
    other.outputs_.clear();
    other.lost_ = false;
    other.enumerated_ = false;
}

WaylandDisplay& WaylandDisplay::operator=(WaylandDisplay&& other) noexcept {
    if (this != &other) {
        this->~WaylandDisplay();
        new (this) WaylandDisplay(std::move(other));
    }
    return *this;
}

WaylandDisplay::~WaylandDisplay() {
    if (display_ == nullptr) {
        return;
    }
    // Protocol order teardown: bound globals, then the registry, then the
    // connection (children before the display).
    if (cursor_shape_manager_ != nullptr) {
        wp_cursor_shape_manager_v1_destroy(cursor_shape_manager_);
    }
    if (decoration_manager_ != nullptr) {
        zxdg_decoration_manager_v1_destroy(decoration_manager_);
    }
    if (text_input_manager_ != nullptr) {
        zwp_text_input_manager_v3_destroy(text_input_manager_);
    }
    if (data_device_manager_ != nullptr) {
        wl_data_device_manager_destroy(data_device_manager_);
    }
    if (presentation_ != nullptr) {
        wp_presentation_destroy(presentation_);
    }
    if (viewporter_ != nullptr) {
        wp_viewporter_destroy(viewporter_);
    }
    if (fractional_scale_manager_ != nullptr) {
        wp_fractional_scale_manager_v1_destroy(fractional_scale_manager_);
    }
    if (layer_shell_ != nullptr) {
        zwlr_layer_shell_v1_destroy(layer_shell_);
    }
    if (wm_base_ != nullptr) {
        xdg_wm_base_destroy(wm_base_);
    }
    for (OutputGlobal& output : outputs_) {
        if (output.output != nullptr) {
            wl_output_destroy(output.output);
        }
    }
    for (SeatGlobal& seat : seats_) {
        if (seat.seat != nullptr) {
            wl_seat_destroy(seat.seat);
        }
    }
    if (shm_ != nullptr) {
        wl_shm_destroy(shm_);
    }
    if (compositor_ != nullptr) {
        wl_compositor_destroy(compositor_);
    }
    if (registry_ != nullptr) {
        wl_registry_destroy(registry_);
    }
    wl_display_disconnect(display_);
}

Result<WaylandDisplay> WaylandDisplay::connect(const std::string& socket) {
    WaylandDisplay display;
    display.socket_ = socket.empty() ? "(session default)" : socket;
    display.display_ =
        wl_display_connect(socket.empty() ? nullptr : socket.c_str());
    if (display.display_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "WaylandDisplay::connect: no compositor at WAYLAND_DISPLAY=" +
                (socket.empty() ? std::string("(session default)")
                                : socket)));
    }
    display.registry_ = wl_display_get_registry(display.display_);
    if (display.registry_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "WaylandDisplay::connect: wl_display_get_registry failed"));
    }
    wl_registry_add_listener(display.registry_, &kRegistryListener, &display);
    wl_display_add_listener(display.display_, &kDisplayListener, &display);
    // Two roundtrips: the first delivers the globals, the second the
    // bind-follow-up events (seat capabilities, output details).
    wl_display_roundtrip(display.display_);
    wl_display_roundtrip(display.display_);
    if (display.lost_) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "WaylandDisplay::connect: the compositor raised a protocol "
            "error during enumeration"));
    }
    display.caps_.seat_count =
        static_cast<std::uint32_t>(display.seats_.size());
    display.caps_.output_count =
        static_cast<std::uint32_t>(display.outputs_.size());
    display.enumerated_ = true;
    if (!display.caps_.compositor || !display.caps_.shm ||
        !display.caps_.wm_base) {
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
    if (display_ != nullptr && !lost_) {
        wl_display_roundtrip(display_);
    }
}

} // namespace fluido::linux_host
