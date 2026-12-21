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
//
// Listener lifetime: libwayland keeps a proxy listener's user-data
// pointer forever and accepts exactly one registration per proxy, and
// this class is movable (created through Result and moved into its
// owner's storage). All binding state therefore lives in a heap Impl
// that the moves transfer, and the registry listener names the Impl; a
// later global add/remove of a long-lived session reaches the live
// object, not the abandoned storage of a construction temporary.
//
// Display errors: libwayland-client installs its own internal listener
// on the wl_display proxy at connect time (verified against libwayland
// 1.23.1 wl_display_connect_to_fd), so an application-side
// wl_display_add_listener registration is always rejected with the
// "proxy already has listener" warning. The connection state is watched
// through the documented failure contract instead: roundtrip() checks
// the wl_display_roundtrip result and wl_display_get_error, and the
// event loop's prepare/read/flush cycle treats a dispatch failure as the
// terminal condition.

#include <cstdint>
#include <memory>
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
    std::uint32_t name = 0; // registry name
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
    WaylandDisplay();
    WaylandDisplay(WaylandDisplay&&) noexcept;
    WaylandDisplay& operator=(WaylandDisplay&&) noexcept;
    ~WaylandDisplay();

    // Connects to the compositor (the default WAYLAND_DISPLAY of the
    // session, or the explicit socket name) and performs the initial
    // registry roundtrip; failures return explicit errors.
    [[nodiscard]] static Result<class WaylandDisplay> connect(
        const std::string& socket = "");

    // Blocks until all requests are processed (used at registration points
    // only; the event loop owns the steady-state dispatch). A failed
    // roundtrip marks the connection lost.
    void roundtrip();

    wl_display* get() const noexcept;
    wl_compositor* compositor() const noexcept;
    wl_shm* shm() const noexcept;
    xdg_wm_base* wm_base() const noexcept;
    zwlr_layer_shell_v1* layer_shell() const noexcept;
    wp_fractional_scale_manager_v1* fractional_scale_manager() const noexcept;
    wp_viewporter* viewporter() const noexcept;
    wp_presentation* presentation() const noexcept;
    struct wl_data_device_manager* data_device_manager() const noexcept;
    struct zwp_text_input_manager_v3* text_input_manager() const noexcept;
    struct zxdg_decoration_manager_v1* decoration_manager() const noexcept;
    struct wp_cursor_shape_manager_v1* cursor_shape_manager() const noexcept;

    const DisplayCapabilities& capabilities() const noexcept;
    const std::vector<SeatGlobal>& seats() const noexcept;
    const std::vector<OutputGlobal>& outputs() const noexcept;

    // The connection was lost (a roundtrip or dispatch error was
    // observed); the application tears its windows down instead of
    // presenting into a dead socket.
    bool lost() const noexcept;

    // The initial registry enumeration finished (at least one roundtrip
    // ran; the first prepare/dispatch cycle completes the seat/output
    // details lazily and this stays false until the initial events
    // arrived).
    bool enumerated() const noexcept;

    // Socket identity for diagnostics.
    const std::string& socket_name() const noexcept;

private:
    friend struct DisplayRegistryCallbacks; // defined in display.cpp
    struct Impl; // the heap state the registry listener names
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido::linux_host
