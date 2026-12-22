// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "drag_drop.hpp"

#include "clipboard.hpp"

#include <utility>

namespace fluido::linux_host {

// The drag source's listener: serve the payload, end the drag on the
// compositor's cancel/finish (this source never serves the selection).
struct DragSourceCallbacks {
    static void target(void*, wl_data_source*, const char*) {
        // The negotiated MIME type is informational; the drag can always
        // produce its offered text payload.
    }
    static void send(void* data, wl_data_source*, const char*, int fd);
    static void cancelled(void* data, wl_data_source* source);
    static void dnd_drop_performed(void* data, wl_data_source* source);
    static void dnd_finished(void* data, wl_data_source* source);
    static void source_action(void*, wl_data_source*, std::uint32_t) {}
};

constexpr wl_data_source_listener kDragSourceListener{
    &DragSourceCallbacks::target,
    &DragSourceCallbacks::send,
    &DragSourceCallbacks::cancelled,
    &DragSourceCallbacks::dnd_drop_performed,
    &DragSourceCallbacks::dnd_finished,
    &DragSourceCallbacks::source_action};

DragDrop::DragDrop(DragDrop&& other) noexcept
    : channel_(other.channel_),
      drag_source_(other.drag_source_),
      drag_mime_types_(std::move(other.drag_mime_types_)),
      drag_payload_(std::move(other.drag_payload_)),
      target_surface_(other.target_surface_),
      target_offer_(other.target_offer_) {
    other.channel_ = nullptr;
    other.drag_source_ = nullptr;
    other.target_surface_ = nullptr;
    other.target_offer_ = nullptr;
}

DragDrop& DragDrop::operator=(DragDrop&& other) noexcept {
    if (this != &other) {
        this->~DragDrop();
        new (this) DragDrop(std::move(other));
    }
    return *this;
}

DragDrop::~DragDrop() {
    if (drag_source_ != nullptr) {
        wl_data_source_destroy(drag_source_);
        drag_source_ = nullptr;
    }
    // The channel owns every offer object; a pending drop receive must
    // not outlive this object (its completion captures this pointer), so
    // it completes Cancelled now while the destructor body still runs.
    if (channel_ != nullptr) {
        channel_->cancel_target_receive();
    }
}

void DragDrop::attach(ClipboardChannel* channel) {
    channel_ = channel;
}

Result<void> DragDrop::start_drag(wl_surface* origin,
                                  std::vector<std::string> mime_types,
                                  std::string payload, std::uint32_t serial) {
    if (channel_ == nullptr || !channel_->is_attached()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "start_drag: the drag needs its attached data-device "
            "channel"));
    }
    if (origin == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "start_drag: the drag needs a surface of this process"));
    }
    if (serial == 0) {
        // A drag without the serial of an arming interaction is refused;
        // the compositor would raise a protocol error otherwise.
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "start_drag: a drag requires the serial of the arming press"));
    }
    if (mime_types.empty()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "start_drag: the drag needs at least one MIME type"));
    }
    if (drag_source_ != nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "start_drag: a drag of this seat is already active"));
    }
    // A dedicated source per drag: its cancel/finish never destroys the
    // selection source or clears an owned selection (the historical
    // single-source design could not tell the two lifetimes apart).
    wl_data_source* const source = wl_data_device_manager_create_data_source(
        channel_->data_device_manager());
    if (source == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "start_drag: data source creation failed"));
    }
    wl_data_source_add_listener(source, &kDragSourceListener, this);
    for (const std::string& mime : mime_types) {
        wl_data_source_offer(source, mime.c_str());
    }
    drag_source_ = source;
    drag_mime_types_ = std::move(mime_types);
    drag_payload_ = std::move(payload);
    // The drag icon may be null: the compositor renders the drag without
    // an icon surface.
    wl_data_device_start_drag(channel_->data_device(), source, origin,
                               nullptr, serial);
    return {};
}

void DragDrop::on_enter(wl_surface* surface, wl_data_offer* offer,
                       float x, float y) {
    target_surface_ = surface;
    target_offer_ = offer;
    target_x_ = x;
    target_y_ = y;
}

void DragDrop::on_motion(float x, float y) {
    target_x_ = x;
    target_y_ = y;
}

void DragDrop::on_leave() {
    target_surface_ = nullptr;
    target_offer_ = nullptr;
}

void DragDrop::on_drop() {
    if (target_offer_ == nullptr || target_surface_ == nullptr) {
        return;
    }
    // Receive at the drop (not at enter: the transfer happens when the
    // user released the payload onto the target; receiving at enter
    // would commit hovering data). The entered offer was accepted for
    // one of these types at the enter; the receive completes the
    // delivery below.
    receive_target_payload(
        {"text/plain;charset=utf-8", "text/plain"});
}

void DragDrop::drop_finished_transfers() {
    if (channel_ != nullptr) {
        channel_->drop_finished_transfers();
    }
}

void DragDrop::receive_target_payload(
    const std::vector<std::string>& mime_types) {
    wl_surface* const surface = target_surface_;
    const float drop_x = target_x_;
    const float drop_y = target_y_;
    channel_->receive_offer_payload(
        target_offer_, mime_types,
        [this, surface, drop_x, drop_y](
            Result<ClipboardChannel::Payload> payload) {
            if (payload.has_value() && on_drop_delivered) {
                on_drop_delivered(surface,
                                  Drop{payload->mime_type,
                                       payload->data, drop_x, drop_y});
            }
        });
}

// --- The drag source's protocol callbacks -----------------------------------------

void DragSourceCallbacks::send(void* data, wl_data_source*, const char*,
                               int fd) {
    auto* self = static_cast<DragDrop*>(data);
    self->channel_->serve_payload(fd, self->drag_payload_);
}

void DragSourceCallbacks::cancelled(void* data, wl_data_source* source) {
    auto* self = static_cast<DragDrop*>(data);
    if (self->drag_source_ == source) {
        wl_data_source_destroy(source);
        self->drag_source_ = nullptr;
        self->target_surface_ = nullptr;
        self->target_offer_ = nullptr;
    }
}

void DragSourceCallbacks::dnd_drop_performed(void*, wl_data_source*) {
    // The transfer itself completes through the drop receive; the
    // compositor follows with dnd_finished (which retires the source).
}

void DragSourceCallbacks::dnd_finished(void* data,
                                       wl_data_source* source) {
    auto* self = static_cast<DragDrop*>(data);
    if (self->drag_source_ == source) {
        wl_data_source_destroy(source);
        self->drag_source_ = nullptr;
        self->target_surface_ = nullptr;
        self->target_offer_ = nullptr;
    }
}

} // namespace fluido::linux_host
