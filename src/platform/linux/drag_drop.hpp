// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the drag-and-drop lifecycle of one seat
// (ARCHITECTURE.txt section 9.2, IMPLEMENTATION.txt section 12.2). One
// DragDrop object owns the drag state machine: a dedicated wl_data_source
// per started drag (independent of the clipboard selection source, so a
// cancelled drag never disturbs an owned selection), the entered-target
// interpretation of the data-device enter/motion/leave/drop events and
// the delivery of a bounded text drop to the host's callback. The
// wl_data_offer objects and every fd pump stay owned by the clipboard
// channel (the data device owner); this class drives them through its
// narrow accessor interface.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <fluido/foundation/error.hpp>

#include "wayland_surface.hpp"

struct wl_data_device;
struct wl_data_source;
struct wl_data_offer;

namespace fluido::linux_host {

class ClipboardChannel;

class DragDrop {
public:
    // One delivered drop: the chosen MIME type, the bounded payload and
    // the surface-local logical position where the pointer released it.
    struct Drop {
        std::string mime_type;
        std::string data;
        float x = 0.0F;
        float y = 0.0F;
    };

    DragDrop() = default;
    DragDrop(DragDrop&& other) noexcept;
    DragDrop& operator=(DragDrop&& other) noexcept;
    ~DragDrop();

    // Binds the drag lifecycle to its data-device channel. The channel
    // outlives this object (the host owns one channel per seat).
    void attach(ClipboardChannel* channel);

    // Starts a drag from one of our surfaces. `serial` must be the serial
    // of the arming interaction (a zero serial is refused: the compositor
    // would raise a protocol error). The drag's source serves the payload
    // until the compositor cancels or finishes it.
    [[nodiscard]] Result<void> start_drag(wl_surface* origin,
                                          std::vector<std::string> mime_types,
                                          std::string payload,
                                          std::uint32_t serial);

    // The drag events the channel forwards from its data-device
    // listener. `offer` is the channel's current offer object; the
    // channel keeps its ownership (it destroys it at leave or when a
    // newer offer arrives). `x`/`y` are the drag position in the target
    // surface's local logical coordinates (the same space as the seat's
    // pointer events).
    void on_enter(wl_surface* surface, wl_data_offer* offer,
                  float x, float y);
    void on_motion(float x, float y);
    void on_leave();
    void on_drop();

    // Drops the finished transfer pumps at the host's event-loop
    // boundary (the channel provides the actual pumping).
    void drop_finished_transfers();

    bool drag_active() const noexcept { return drag_source_ != nullptr; }
    bool over_our_surface() const noexcept { return target_surface_ != nullptr; }

    // A completed drop onto one of our surfaces.
    std::function<void(wl_surface* surface, Drop payload)> on_drop_delivered;

private:
    // The channel's offer registry reads the current target identity at
    // its sweeps (retire_superseded_offers); the drag source's protocol
    // callbacks retire the drag.
    friend class ClipboardChannel;
    friend struct DragSourceCallbacks;

    // Receives the entered offer's payload for the first accepted MIME
    // type of `mime_types` and delivers it through on_drop_delivered
    // exactly once; the channel owns the offer object, the receive pipe
    // and the pump.
    void receive_target_payload(const std::vector<std::string>& mime_types);

    ClipboardChannel* channel_ = nullptr;
    // The dedicated drag source (never the selection source): destroyed
    // on the compositor's cancelled/dnd_finished of this drag.
    wl_data_source* drag_source_ = nullptr;
    std::vector<std::string> drag_mime_types_;
    std::string drag_payload_;
    // The target the pointer currently drags over (one of our surfaces).
    wl_surface* target_surface_ = nullptr;
    wl_data_offer* target_offer_ = nullptr;
    float target_x_ = 0.0F;
    float target_y_ = 0.0F;
};

} // namespace fluido::linux_host
