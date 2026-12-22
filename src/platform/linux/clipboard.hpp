// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the wl_data_device infrastructure of
// one seat (ARCHITECTURE.txt section 9.2, IMPLEMENTATION.txt section
// 12.2). The channel owns the data device, the offer registry (every
// wl_data_offer of this device: one current offer until the next
// data_offer event supersedes it, plus the offers whose receive is still
// in flight), the clipboard selection source and the bounded nonblocking
// fd pumps of all data transfers. The drag-and-drop lifecycle
// (drag_drop.hpp) drives its dedicated source through this channel's
// narrow interface; the enter/motion/leave/drop events of the device
// are forwarded to it. Nothing blocks the UI thread and no transfer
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
    WaylandEventLoop::Watch pump_once(bool writable);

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

// One live wl_data_offer of the device: the selection offer and the
// drag's target offer can be alive at the same time; its announced MIME
// types accumulate until the offer retires.
struct TrackedOffer {
    wl_data_offer* offer = nullptr;
    std::vector<std::string> mimes;
};

class DragDrop;

// The data device of one seat.
class ClipboardChannel {
public:
    // The result of one bounded payload read.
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

    bool is_attached() const noexcept { return device_ != nullptr; }
    wl_data_device_manager* data_device_manager() const noexcept {
        return display_ == nullptr ? nullptr
                                   : display_->data_device_manager();
    }
    wl_data_device* data_device() const noexcept { return device_; }
    WaylandEventLoop* event_loop() const noexcept { return loop_; }

    // The drag lifecycle this channel forwards the device's drag events
    // to (the host attaches its per-seat DragDrop; non-owning).
    void attach_drag(DragDrop* drag) { drag_ = drag; }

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

    // Receives one specific offer's payload (the drag's entered target
    // offer): the first MIME type of `mime_types` the offer announced.
    // The channel owns the offer object and the receive pipe; the
    // completion fires exactly once with the bounded payload.
    void receive_offer_payload(
        wl_data_offer* offer, const std::vector<std::string>& mime_types,
        std::function<void(Result<Payload>)> completion);

    // Serves `payload` into the compositor's read fd of one send event
    // (the selection or a drag source): the bounded write pump closes the
    // descriptor.
    void serve_payload(int fd, const std::string& payload);

    // Drops the finished transfer pumps; the host calls this at every
    // event-loop boundary (the pumps completed inside the iteration).
    void drop_finished_transfers();

    // Cancels the pending drop receive (the drag lifecycle's owner ends
    // before the transfer): the completion fires Cancelled exactly once.
    void cancel_target_receive() {
        if (target_pump_ != nullptr) {
            target_pump_->cancel();
        }
    }

    // Cancels the pending selection read (a session's cancellation): the
    // completion fires Cancelled exactly once.
    void cancel_read() {
        if (read_pump_ != nullptr) {
            read_pump_->cancel();
        }
    }

private:
    friend struct ClipboardCallbacks;
    friend class DragDrop;
    void finish_read(Result<Payload> payload);
    void finish_target_receive(Result<Payload> payload);
    // Destroys every tracked offer that is no longer the selection, the
    // drag's target or the object of an in-flight receive.
    void retire_superseded_offers();

    WaylandDisplay* display_ = nullptr;
    WaylandSeat* seat_ = nullptr;
    WaylandEventLoop* loop_ = nullptr;
    wl_data_device* device_ = nullptr;
    DragDrop* drag_ = nullptr;
    wl_data_source* source_ = nullptr;
    std::vector<std::string> source_mime_types_;
    std::string source_payload_;
    bool selection_owned_ = false;

    // The offer registry: every live wl_data_offer of this device with
    // its MIME types. An offer retires when a newer data_offer replaces
    // its role and its receive (if any) has completed; a receive in
    // flight keeps its offer alive until the pump finishes. One object
    // never has two owners.
    std::vector<TrackedOffer> live_offers_;
    wl_data_offer* selection_offer_ = nullptr;
    wl_data_offer* read_offer_ = nullptr;
    wl_data_offer* target_offer_ = nullptr;
    // The newest announced offer: the candidate the next selection or
    // drag enter claims (it retires when a newer data_offer arrives).
    wl_data_offer* current_offer_ = nullptr;

    // The pending selection read.
    std::function<void(Result<Payload>)> read_completion_;
    std::unique_ptr<DataPump> read_pump_;

    // The pending drop receive.
    std::function<void(Result<Payload>)> target_completion_;
    std::unique_ptr<DataPump> target_pump_;

    // The serving pumps of source sends; finished pumps leave at the
    // next safe boundary.
    std::vector<std::unique_ptr<DataPump>> serve_pumps_;
};

} // namespace fluido::linux_host
