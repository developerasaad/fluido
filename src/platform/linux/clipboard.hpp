// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the wl_data_device infrastructure of
// one seat (ARCHITECTURE.txt section 9.2, IMPLEMENTATION.txt section 12.2).
// Owns the seat's data device, the clipboard selection source, the offer
// readers of pasted content and the drag source/target lifecycle. All
// transfers pump nonblocking file descriptors through the event loop
// with bounded payloads; nothing blocks the UI thread and no transfer
// outlives its seat, surface or session epoch.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "event_loop.hpp"
#include "seat.hpp"

namespace fluido::linux_host {

// The bounded payload of one text transfer (IMPLEMENTATION.txt 12.2 keeps
// the exchange asynchronous and bounded).
constexpr std::size_t kMaxTransferBytes = 1u << 20; // 1 MiB

// One in-flight transfer (read or write) of an offer/source fd.
class DataPump {
public:
    // The completion reports the bounded payload (or the failure) exactly
    // once; the pump removes itself from the loop and closes the fd.
    using Completion = std::function<void(Result<std::string>)>;

    DataPump(WaylandEventLoop& loop, int fd, bool reading,
             std::string payload, Completion completion);
    ~DataPump();

    void cancel();

    // True once the single completion fired (the channel drops the pump
    // at its next safe boundary).
    bool is_done() const noexcept { return done_; }

private:
    WaylandEventLoop::Watch pump_once(bool readable);

    // Completes once with the payload or the error; closes the fd.
    void finish(Result<std::string> result);

    WaylandEventLoop& loop_;
    int fd_ = -1;
    bool reading_ = false;
    std::string buffer_;
    std::size_t written_ = 0;
    Completion completion_;
    bool done_ = false;
};

// The data device of one seat.
class ClipboardChannel {
public:
    // The result of a clipboard read (the completed bounded payload).
    struct Payload {
        std::string mime_type;
        std::string data;
    };

    ClipboardChannel() = default;
    ClipboardChannel(ClipboardChannel&&) noexcept;
    ClipboardChannel& operator=(ClipboardChannel&&) noexcept;
    ~ClipboardChannel();

    [[nodiscard]] Result<void> attach(WaylandDisplay* display,
                                      WaylandSeat* seat,
                                      WaylandEventLoop* loop);

    // Sets the selection of the seat (our process becomes the owner).
    [[nodiscard]] Result<void> set_selection(
        const std::vector<std::string>& mime_types, std::string payload,
        std::uint32_t serial);

    // Reads the current selection: completes asynchronously with the
    // bounded payload of the best offered MIME type (or Unsupported when
    // we own the selection or nothing is offered).
    [[nodiscard]] Result<void> request_read(
        const std::vector<std::string>& accept_mime_types,
        std::function<void(Result<Payload>)> completion);

    // Drops the finished transfer pumps; the host calls this at every
    // event-loop boundary (the pumps completed inside the iteration).
    void drop_finished_transfers();

    // Starts a drag from a surface of ours (the serial of the arming
    // press; zero refuses).
    [[nodiscard]] Result<void> start_drag(
        wl_surface* origin, const std::vector<std::string>& mime_types,
        std::string payload, std::uint32_t serial);

    // A drop delivered to one of our surfaces.
    std::function<void(wl_surface* surface, Payload payload)> on_drop;

private:
    friend struct ClipboardCallbacks;
    void finish_read(Result<Payload> payload);

    WaylandDisplay* display_ = nullptr;
    WaylandSeat* seat_ = nullptr;
    WaylandEventLoop* loop_ = nullptr;
    wl_data_device* device_ = nullptr;
    wl_data_source* source_ = nullptr;
    wl_data_offer* offer_ = nullptr;
    std::vector<std::string> source_mime_types_;
    std::string source_payload_;
    bool selection_owned_ = false;

    // The pending read of the current offer.
    std::vector<std::string> read_accept_;
    std::function<void(Result<Payload>)> read_completion_;
    wl_data_offer* read_offer_ = nullptr;
    std::unique_ptr<DataPump> read_pump_;

    // A drag in flight: our source serves until the compositor cancels
    // or finishes it; the drop target state tracks the entered surface.
    bool drag_active_ = false;
    wl_data_offer* drag_offer_ = nullptr;
    wl_surface* drag_surface_ = nullptr;

    // The selection offer the compositor handed us (the current foreign
    // selection) and its offered MIME types.
    wl_data_offer* selection_offer_ = nullptr;
    std::vector<std::string> offer_mime_types_;

    // The serving pumps of source sends and drag drops; finished pumps
    // leave at the next safe boundary.
    std::vector<std::unique_ptr<DataPump>> serve_pumps_;
};

} // namespace fluido::linux_host
