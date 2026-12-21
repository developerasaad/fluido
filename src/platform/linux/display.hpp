// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the Wayland connection, registry and
// global negotiation (ARCHITECTURE.txt section 9.2). One display
// connection serves every window of the process; globals are bound at the
// minimum of the compositor's advertised version and the versions this
// implementation supports. Removed globals and a lost connection are
// reported to the owner; no invented capability.

#include <cstdint>
#include <string>
#include <vector>

#include <fluido/foundation/error.hpp>

#include <wayland-client.h>

#include "xdg-shell-protocol.h"
#include "viewporter-protocol.h"
#include "presentation-time-protocol.h"
#include "fractional-scale-protocol.h"
#include "text-input-protocol.h"
#include "xdg-decoration-protocol.h"
#include "cursor-shape-protocol.h"
#include "wlr-layer-shell-protocol.h"

namespace fluido::linux_host {

// One advertised output of the compositor (the enter/leave bookkeeping of
// surfaces and the scale resolution use these).
struct OutputGlobal {
    std::uint32_t name = 0; // registry name
    wl_output* output = nullptr;
    std::int32_t logical_width = 0;
    std::int32_t logical_height = 0;
    std::int32_t scale = 1;
    bool has_geometry = false;
    bool has_mode = false;
    bool removed = false;
};

// One advertised seat.
struct SeatGlobal {
    std::uint32_t name = 0;
    wl_seat* seat = nullptr;
    std::uint32_t version = 0;
    bool removed = false;
};

// The observed capability set of the connection; recorded for honest
// capability reporting (no fake globals).
struct DisplayCapabilities {
    bool compositor = false;
    bool shm = false;
    bool wm_base = false;
    bool layer_shell = false;
    bool fractional_scale = false;
    bool viewporter = false;
    bool presentation_time = false;
    bool data_device_manager = false;
    bool text_input_v3 = false;
    bool xdg_decoration = false;
    bool cursor_shape = false;
    std::uint32_t seat_count = 0;
    std::uint32_t output_count = 0;
};

class WaylandDisplay {
public:
    WaylandDisplay() = default;
    WaylandDisplay(WaylandDisplay&&) noexcept;
    WaylandDisplay& operator=(WaylandDisplay&&) noexcept;
    ~WaylandDisplay();

    // Connects to the compositor (the default WAYLAND_DISPLAY of the
    // session, or the explicit socket name) and performs the initial
    // registry roundtrip; failures return explicit errors.
    [[nodiscard]] static Result<class WaylandDisplay> connect(
        const std::string& socket = "");

    // Blocks until all requests are processed (used at registration points
    // only; the event loop owns the steady-state dispatch).
    void roundtrip();

    wl_display* get() const noexcept { return display_; }
    wl_compositor* compositor() const noexcept { return compositor_; }
    wl_shm* shm() const noexcept { return shm_; }
    xdg_wm_base* wm_base() const noexcept { return wm_base_; }
    zwlr_layer_shell_v1* layer_shell() const noexcept {
        return layer_shell_;
    }
    wp_fractional_scale_manager_v1* fractional_scale_manager() const noexcept {
        return fractional_scale_manager_;
    }
    wp_viewporter* viewporter() const noexcept { return viewporter_; }
    wp_presentation* presentation() const noexcept {
        return presentation_;
    }
    struct wl_data_device_manager* data_device_manager() const noexcept {
        return data_device_manager_;
    }
    struct zwp_text_input_manager_v3* text_input_manager() const noexcept {
        return text_input_manager_;
    }
    struct zxdg_decoration_manager_v1* decoration_manager() const noexcept {
        return decoration_manager_;
    }
    struct wp_cursor_shape_manager_v1* cursor_shape_manager() const noexcept {
        return cursor_shape_manager_;
    }

    const DisplayCapabilities& capabilities() const noexcept { return caps_; }
    const std::vector<SeatGlobal>& seats() const noexcept { return seats_; }
    const std::vector<OutputGlobal>& outputs() const noexcept {
        return outputs_;
    }

    // The connection was lost (a display error was observed); the
    // application tears its windows down instead of presenting into a dead
    // socket.
    bool lost() const noexcept { return lost_; }

    // The initial registry enumeration finished (at least one roundtrip
    // ran; the first prepare/dispatch cycle completes the seat/output
    // details lazily and this stays false until the initial events
    // arrived).
    bool enumerated() const noexcept { return enumerated_; }

    // Socket identity for diagnostics.
    const std::string& socket_name() const noexcept { return socket_; }

private:
    friend struct DisplayRegistryCallbacks; // defined in display.cpp

    wl_display* display_ = nullptr;
    wl_registry* registry_ = nullptr;
    wl_compositor* compositor_ = nullptr;
    wl_shm* shm_ = nullptr;
    xdg_wm_base* wm_base_ = nullptr;
    zwlr_layer_shell_v1* layer_shell_ = nullptr;
    wp_fractional_scale_manager_v1* fractional_scale_manager_ = nullptr;
    wp_viewporter* viewporter_ = nullptr;
    wp_presentation* presentation_ = nullptr;
    struct wl_data_device_manager* data_device_manager_ = nullptr;
    struct zwp_text_input_manager_v3* text_input_manager_ = nullptr;
    struct zxdg_decoration_manager_v1* decoration_manager_ = nullptr;
    struct wp_cursor_shape_manager_v1* cursor_shape_manager_ = nullptr;

    std::vector<SeatGlobal> seats_;
    std::vector<OutputGlobal> outputs_;
    DisplayCapabilities caps_{};
    std::string socket_;
    bool lost_ = false;
    bool enumerated_ = false;
};

} // namespace fluido::linux_host
