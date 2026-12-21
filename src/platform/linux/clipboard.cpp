// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "clipboard.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <utility>

namespace fluido::linux_host {

namespace {

constexpr std::size_t kPumpChunk = 64 * 1024;

// Creates the receive pipe of one incoming transfer: the compositor's
// client writes into `write_end`, the pump reads `read_end`.
struct ReceivePipe {
    int read_end = -1;
    int write_end = -1;

    bool create() {
        int fds[2];
        if (::pipe2(fds, O_CLOEXEC | O_NONBLOCK) != 0) {
            return false;
        }
        read_end = fds[0];
        write_end = fds[1];
        return true;
    }
};

} // namespace

// --- DataPump -----------------------------------------------------------------
//
// One bounded, nonblocking transfer of an offer/source descriptor. The
// pump completes exactly once (payload or error), closes its descriptor
// and leaves the loop; the owning channel drops the finished pump at its
// next safe boundary.

DataPump::DataPump(WaylandEventLoop& loop, int fd, bool reading,
                   std::string payload, Completion completion)
    : loop_(loop),
      fd_(fd),
      reading_(reading),
      buffer_(std::move(payload)),
      completion_(std::move(completion)) {
    loop_.add_fd(fd_, reading_ ? WaylandEventLoop::Events::Readable
                               : WaylandEventLoop::Events::Writable,
                 [this](WaylandEventLoop::Events events) {
                     return pump_once(events ==
                                      WaylandEventLoop::Events::Writable);
                 });
}

DataPump::~DataPump() {
    if (fd_ >= 0) {
        loop_.remove_fd(fd_);
        ::close(fd_);
        fd_ = -1;
    }
    // An unfinished pump completes cancelled exactly once (a destroyed
    // channel or a superseded offer).
    if (!done_ && completion_) {
        done_ = true;
        Completion taken = std::move(completion_);
        taken(std::unexpected(Error(
            ErrorCode::Cancelled, "the transfer was cancelled")));
    }
}

void DataPump::finish(Result<std::string> result) {
    done_ = true;
    if (fd_ >= 0) {
        loop_.remove_fd(fd_);
        ::close(fd_);
        fd_ = -1;
    }
    if (completion_) {
        Completion taken = std::move(completion_);
        completion_ = nullptr;
        taken(std::move(result));
    }
}

WaylandEventLoop::Watch DataPump::pump_once(bool writable) {
    if (reading_) {
        char chunk[kPumpChunk];
        const ssize_t got = ::read(fd_, chunk, sizeof(chunk));
        if (got > 0) {
            if (buffer_.size() + static_cast<std::size_t>(got) >
                kMaxTransferBytes) {
                finish(std::unexpected(Error(
                    ErrorCode::InvalidState,
                    "the offered payload exceeds the bounded transfer "
                    "limit")));
                return WaylandEventLoop::Watch::Remove;
            }
            buffer_.append(chunk, static_cast<std::size_t>(got));
            return WaylandEventLoop::Watch::Keep;
        }
        if (got == 0) {
            finish(std::move(buffer_));
            return WaylandEventLoop::Watch::Remove;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return WaylandEventLoop::Watch::Keep;
        }
        finish(std::unexpected(Error(
            ErrorCode::IoFailure,
            std::string("clipboard read failed: ") +
                std::strerror(errno))));
        return WaylandEventLoop::Watch::Remove;
    }
    (void)writable;
    while (written_ < buffer_.size()) {
        const ssize_t put =
            ::write(fd_, buffer_.data() + written_,
                    std::min(kPumpChunk, buffer_.size() - written_));
        if (put > 0) {
            written_ += static_cast<std::size_t>(put);
            continue;
        }
        if (put < 0 && (errno == EAGAIN || errno == EWOULDBLOCK ||
                        errno == EINTR)) {
            return WaylandEventLoop::Watch::Keep;
        }
        if (put < 0 && errno == EPIPE) {
            finish(std::unexpected(Error(
                ErrorCode::Cancelled,
                "the receiving side closed the transfer")));
            return WaylandEventLoop::Watch::Remove;
        }
        finish(std::unexpected(Error(
            ErrorCode::IoFailure,
            std::string("clipboard write failed: ") +
                std::strerror(errno))));
        return WaylandEventLoop::Watch::Remove;
    }
    finish(std::move(buffer_));
    return WaylandEventLoop::Watch::Remove;
}

// --- The protocol callbacks ------------------------------------------------------

struct ClipboardCallbacks {
    static void data_offer(void* data, wl_data_device*, wl_data_offer* offer);
    static void selection(void* data, wl_data_device*,
                          wl_data_offer* offer);
    static void motion(void* data, wl_data_device*, std::uint32_t time,
                       wl_fixed_t x, wl_fixed_t y);
    static void enter(void* data, wl_data_device*, std::uint32_t serial,
                      wl_surface* surface, wl_fixed_t x, wl_fixed_t y,
                      wl_data_offer* offer);
    static void drop(void* data, wl_data_device*);
    static void leave(void* data, wl_data_device*);

    static void target(void* data, wl_data_source*, const char* mime_type);
    static void send(void* data, wl_data_source*, const char* mime_type,
                     int fd);
    static void cancelled(void* data, wl_data_source* source);
    static void dnd_drop_performed(void* data, wl_data_source*);
    static void dnd_finished(void* data, wl_data_source* source);
    static void source_action(void* data, wl_data_source*,
                              std::uint32_t action);

    static void offer_mime(void* data, wl_data_offer* offer,
                           const char* mime_type);
    static void offer_source_actions(void* data, wl_data_offer*,
                                     std::uint32_t actions);
    static void offer_action(void* data, wl_data_offer*,
                             std::uint32_t action);
};

// The listener structs at namespace scope: libwayland keeps the pointer,
// and the out-of-line bodies below find them after this point.
constexpr wl_data_device_listener kDataDeviceListener{
    &ClipboardCallbacks::data_offer,
    &ClipboardCallbacks::enter,
    &ClipboardCallbacks::leave,
    &ClipboardCallbacks::motion,
    &ClipboardCallbacks::drop,
    &ClipboardCallbacks::selection};
constexpr wl_data_source_listener kDataSourceListener{
    &ClipboardCallbacks::target,
    &ClipboardCallbacks::send,
    &ClipboardCallbacks::cancelled,
    &ClipboardCallbacks::dnd_drop_performed,
    &ClipboardCallbacks::dnd_finished,
    &ClipboardCallbacks::source_action};
constexpr wl_data_offer_listener kDataOfferListener{
    &ClipboardCallbacks::offer_mime,
    &ClipboardCallbacks::offer_source_actions,
    &ClipboardCallbacks::offer_action};

void ClipboardCallbacks::data_offer(void* data, wl_data_device*,
                                    wl_data_offer* offer) {
    auto* self = static_cast<ClipboardChannel*>(data);
    // A fresh offer supersedes the stale one; its MIME types arrive
    // through the offer's listener.
    if (self->offer_ != nullptr && self->offer_ != offer &&
        self->offer_ != self->read_offer_) {
        wl_data_offer_destroy(self->offer_);
    }
    self->offer_ = offer;
    self->offer_mime_types_.clear();
    wl_data_offer_add_listener(offer, &kDataOfferListener, self);
}

void ClipboardCallbacks::selection(void* data, wl_data_device*,
                                    wl_data_offer* offer) {
    auto* self = static_cast<ClipboardChannel*>(data);
    self->selection_offer_ = offer;
    self->offer_mime_types_.clear();
    if (offer != nullptr) {
        // The compositor handed us a foreign selection; our source (if
        // any) receives its cancelled event when it is replaced.
        wl_data_offer_add_listener(offer, &kDataOfferListener, self);
    }
}

void ClipboardCallbacks::motion(void*, wl_data_device*, std::uint32_t,
                                wl_fixed_t, wl_fixed_t) {}

void ClipboardCallbacks::enter(void* data, wl_data_device*,
                               std::uint32_t serial, wl_surface* surface,
                               wl_fixed_t, wl_fixed_t, wl_data_offer* offer) {
    auto* self = static_cast<ClipboardChannel*>(data);
    if (self->drag_offer_ != nullptr && self->drag_offer_ != offer) {
        wl_data_offer_destroy(self->drag_offer_);
    }
    self->drag_offer_ = offer;
    self->drag_surface_ = surface;
    wl_data_offer_accept(offer, serial, nullptr);
}

void ClipboardCallbacks::drop(void* data, wl_data_device*) {
    auto* self = static_cast<ClipboardChannel*>(data);
    if (self->drag_offer_ == nullptr || self->loop_ == nullptr) {
        return;
    }
    for (const char* mime :
         {"text/plain;charset=utf-8", "text/plain"}) {
        ReceivePipe pipe;
        if (!pipe.create()) {
            break;
        }
        wl_data_offer_receive(self->drag_offer_, mime, pipe.write_end);
        wl_surface* const surface = self->drag_surface_;
        auto pump = std::make_unique<DataPump>(
            *self->loop_, pipe.read_end, /*reading=*/true, "",
            [self, surface,
             mime = std::string(mime)](Result<std::string> payload) {
                if (payload.has_value() && self->on_drop) {
                    self->on_drop(surface, ClipboardChannel::Payload{
                                                mime, *payload});
                }
            });
        // The write end belongs to the compositor (receive transferred
        // it); the pump owns the read end.
        ::close(pipe.write_end);
        self->serve_pumps_.push_back(std::move(pump));
        return;
    }
}

void ClipboardCallbacks::leave(void* data, wl_data_device*) {
    auto* self = static_cast<ClipboardChannel*>(data);
    self->drag_surface_ = nullptr;
    if (self->drag_offer_ != nullptr) {
        wl_data_offer_destroy(self->drag_offer_);
        self->drag_offer_ = nullptr;
    }
}

void ClipboardCallbacks::target(void*, wl_data_source*, const char*) {
    // The negotiated MIME type is informational; the serving side can
    // always produce the offered text payload.
}

void ClipboardCallbacks::send(void* data, wl_data_source*, const char*,
                              int fd) {
    auto* self = static_cast<ClipboardChannel*>(data);
    if (self->loop_ == nullptr) {
        if (fd >= 0) {
            ::close(fd);
        }
        return;
    }
    if (fd < 0) {
        return;
    }
    // Serve the pending payload (the selection or the drag source)
    // through the bounded pump; the pump closes the descriptor.
    self->serve_pumps_.push_back(std::make_unique<DataPump>(
        *self->loop_, fd, /*reading=*/false, self->source_payload_,
        [](Result<std::string>) {}));
}

void ClipboardCallbacks::cancelled(void* data, wl_data_source* source) {
    auto* self = static_cast<ClipboardChannel*>(data);
    if (self->source_ == source) {
        wl_data_source_destroy(source);
        self->source_ = nullptr;
        self->selection_owned_ = false;
        self->drag_active_ = false;
    }
}

void ClipboardCallbacks::dnd_drop_performed(void*, wl_data_source*) {}

void ClipboardCallbacks::dnd_finished(void* data,
                                      wl_data_source* source) {
    auto* self = static_cast<ClipboardChannel*>(data);
    if (self->source_ == source) {
        wl_data_source_destroy(source);
        self->source_ = nullptr;
        self->drag_active_ = false;
    }
}

void ClipboardCallbacks::source_action(void*, wl_data_source*,
                                        std::uint32_t) {}

void ClipboardCallbacks::offer_mime(void* data, wl_data_offer*,
                                    const char* mime_type) {
    auto* self = static_cast<ClipboardChannel*>(data);
    if (mime_type != nullptr) {
        self->offer_mime_types_.push_back(mime_type);
    }
}

void ClipboardCallbacks::offer_source_actions(void*, wl_data_offer*,
                                              std::uint32_t) {}

void ClipboardCallbacks::offer_action(void*, wl_data_offer*,
                                       std::uint32_t) {}

// --- ClipboardChannel -----------------------------------------------------------

ClipboardChannel::ClipboardChannel(ClipboardChannel&& other) noexcept
    : display_(other.display_),
      seat_(other.seat_),
      loop_(other.loop_),
      device_(other.device_),
      source_(other.source_),
      offer_(other.offer_),
      source_mime_types_(std::move(other.source_mime_types_)),
      source_payload_(std::move(other.source_payload_)),
      selection_owned_(other.selection_owned_),
      offer_mime_types_(std::move(other.offer_mime_types_)),
      read_completion_(std::move(other.read_completion_)),
      read_offer_(other.read_offer_),
      selection_offer_(other.selection_offer_),
      drag_active_(other.drag_active_),
      drag_offer_(other.drag_offer_),
      drag_surface_(other.drag_surface_) {
    other.device_ = nullptr;
    other.source_ = nullptr;
    other.offer_ = nullptr;
    other.read_offer_ = nullptr;
    other.selection_offer_ = nullptr;
    other.drag_offer_ = nullptr;
    other.drag_surface_ = nullptr;
    other.selection_owned_ = false;
    other.drag_active_ = false;
}

ClipboardChannel& ClipboardChannel::operator=(
    ClipboardChannel&& other) noexcept {
    if (this != &other) {
        this->~ClipboardChannel();
        new (this) ClipboardChannel(std::move(other));
    }
    return *this;
}

ClipboardChannel::~ClipboardChannel() {
    // The pumps complete cancelled exactly once through their
    // destructor, then the protocol objects die in role order.
    serve_pumps_.clear();
    read_pump_.reset();
    if (source_ != nullptr) {
        wl_data_source_destroy(source_);
    }
    if (offer_ != nullptr && offer_ != read_offer_) {
        wl_data_offer_destroy(offer_);
    }
    if (read_offer_ != nullptr) {
        wl_data_offer_destroy(read_offer_);
    }
    if (drag_offer_ != nullptr) {
        wl_data_offer_destroy(drag_offer_);
    }
    if (device_ != nullptr) {
        wl_data_device_destroy(device_);
    }
}

Result<void> ClipboardChannel::attach(WaylandDisplay* display,
                                      WaylandSeat* seat,
                                      WaylandEventLoop* loop) {
    if (display == nullptr || seat == nullptr || loop == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "ClipboardChannel::attach: display, seat and loop are "
            "required"));
    }
    if (display->data_device_manager() == nullptr) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "ClipboardChannel::attach: the compositor has no "
            "wl_data_device_manager (no clipboard capability)"));
    }
    display_ = display;
    seat_ = seat;
    loop_ = loop;
    device_ = wl_data_device_manager_get_data_device(
        display->data_device_manager(), seat->seat());
    if (device_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "ClipboardChannel::attach: get_data_device failed"));
    }
    wl_data_device_add_listener(device_, &kDataDeviceListener, this);
    return {};
}

void ClipboardChannel::drop_finished_transfers() {
    serve_pumps_.erase(
        std::remove_if(serve_pumps_.begin(), serve_pumps_.end(),
                       [](const std::unique_ptr<DataPump>& pump) {
                           return pump->is_done();
                       }),
        serve_pumps_.end());
    if (read_pump_ != nullptr && read_pump_->is_done()) {
        read_pump_.reset();
    }
}

Result<void> ClipboardChannel::set_selection(
    const std::vector<std::string>& mime_types, std::string payload,
    std::uint32_t serial) {
    if (display_ == nullptr || device_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "set_selection: the clipboard channel is not attached"));
    }
    if (mime_types.empty() || payload.size() > kMaxTransferBytes) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "set_selection: the payload needs one MIME type and the "
            "bounded size"));
    }
    if (source_ != nullptr && !drag_active_) {
        wl_data_source_destroy(source_);
        source_ = nullptr;
    }
    source_ = wl_data_device_manager_create_data_source(
        display_->data_device_manager());
    if (source_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "set_selection: data source creation failed"));
    }
    wl_data_source_add_listener(source_, &kDataSourceListener, this);
    for (const std::string& mime : mime_types) {
        wl_data_source_offer(source_, mime.c_str());
    }
    source_mime_types_ = mime_types;
    source_payload_ = std::move(payload);
    // The serial scopes the ownership change to the current seat state
    // (the serial of the keyboard focus the host observed, never a
    // fabricated one).
    wl_data_device_set_selection(device_, source_, serial);
    selection_owned_ = true;
    return {};
}

Result<void> ClipboardChannel::request_read(
    const std::vector<std::string>& accept_mime_types,
    std::function<void(Result<Payload>)> completion) {
    if (read_pump_ != nullptr || read_completion_ != nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "request_read: a read is already pending"));
    }
    if (selection_owned_) {
        // We are the owner: the session keeps its own text (the
        // privacy-safe shortcut; no roundtrip through the compositor).
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "request_read: this process owns the selection"));
    }
    if (selection_offer_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "request_read: no selection is offered"));
    }
    std::string chosen;
    for (const std::string& accept : accept_mime_types) {
        if (std::find(offer_mime_types_.begin(), offer_mime_types_.end(),
                      accept) != offer_mime_types_.end()) {
            chosen = accept;
            break;
        }
    }
    if (chosen.empty()) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "request_read: none of the accepted MIME types is offered"));
    }
    ReceivePipe pipe;
    if (!pipe.create()) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "request_read: the receive pipe could not be created"));
    }
    wl_data_offer_receive(selection_offer_, chosen.c_str(), pipe.write_end);
    read_offer_ = selection_offer_;
    read_completion_ = std::move(completion);
    read_pump_ = std::make_unique<DataPump>(
        *loop_, pipe.read_end, /*reading=*/true, "",
        [this, mime = chosen](Result<std::string> payload) {
            if (payload.has_value()) {
                finish_read(Payload{mime, std::move(*payload)});
            } else {
                finish_read(std::unexpected(payload.error()));
            }
        });
    // Ownership contract of wl_data_offer_receive: the write end belongs
    // to the compositor; close this side's reference now. The pump owns
    // the read end and closes it at its completion.
    ::close(pipe.write_end);
    return {};
}

void ClipboardChannel::finish_read(Result<Payload> payload) {
    if (read_offer_ != nullptr) {
        wl_data_offer_destroy(read_offer_);
        read_offer_ = nullptr;
    }
    if (read_completion_) {
        auto completion = std::move(read_completion_);
        read_completion_ = nullptr;
        completion(std::move(payload));
    }
}

Result<void> ClipboardChannel::start_drag(
    wl_surface* origin, const std::vector<std::string>& mime_types,
    std::string payload, std::uint32_t serial) {
    if (display_ == nullptr || device_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "start_drag: the channel is not attached"));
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
    if (source_ != nullptr && !drag_active_) {
        wl_data_source_destroy(source_);
        source_ = nullptr;
    }
    source_ = wl_data_device_manager_create_data_source(
        display_->data_device_manager());
    if (source_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure, "start_drag: source creation failed"));
    }
    wl_data_source_add_listener(source_, &kDataSourceListener, this);
    for (const std::string& mime : mime_types) {
        wl_data_source_offer(source_, mime.c_str());
    }
    source_mime_types_ = mime_types;
    source_payload_ = std::move(payload);
    drag_active_ = true;
    // The drag icon may be null: the compositor renders without one.
    wl_data_device_start_drag(device_, source_, origin, nullptr, serial);
    return {};
}

} // namespace fluido::linux_host
