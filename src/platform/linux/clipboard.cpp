// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "clipboard.hpp"

#include "drag_drop.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <utility>

namespace fluido::linux_host {

namespace {

constexpr std::size_t kPumpChunk = 64 * 1024;

// The MIME types a drop target of this toolkit receives (the first one
// the entered offer announces wins; the receive and the delivery use
// the same preference order).
const std::vector<std::string>& drop_mime_types() {
    static const std::vector<std::string> types = {
        "text/plain;charset=utf-8", "text/plain"};
    return types;
}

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

void DataPump::cancel() {
    if (!done_) {
        finish(std::unexpected(Error(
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
            std::string("data transfer read failed: ") +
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
            std::string("data transfer write failed: ") +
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
// The selection source's listener: this source never serves a drag (the
// drag lifecycle owns its dedicated source), so its dnd slots stay null.
constexpr wl_data_source_listener kDataSourceListener{
    &ClipboardCallbacks::target,
    &ClipboardCallbacks::send,
    &ClipboardCallbacks::cancelled,
    nullptr,
    nullptr,
    nullptr};
constexpr wl_data_offer_listener kDataOfferListener{
    &ClipboardCallbacks::offer_mime,
    &ClipboardCallbacks::offer_source_actions,
    &ClipboardCallbacks::offer_action};

void ClipboardCallbacks::data_offer(void* data, wl_data_device*,
                                    wl_data_offer* offer) {
    auto* self = static_cast<ClipboardChannel*>(data);
    TrackedOffer tracked;
    tracked.offer = offer;
    self->live_offers_.push_back(std::move(tracked));
    wl_data_offer_add_listener(offer, &kDataOfferListener, self);
    // The newest offer is the candidate the next selection or drag
    // enter names: it stays alive until a newer data_offer supersedes
    // it or its round ends (the compositor destroys the object itself
    // after the enter round it belongs to). Retiring it here - before
    // the enter/selection that claims it arrives - would destroy the
    // offer the drag enter needs, and the enter would carry a null
    // offer the drop receive can never use.
    self->current_offer_ = offer;
    self->retire_superseded_offers();
}

void ClipboardCallbacks::selection(void* data, wl_data_device*,
                                   wl_data_offer* offer) {
    auto* self = static_cast<ClipboardChannel*>(data);
    // Clear the replaced selection's identity first so the registry
    // sweep retires its offer (a receive in flight keeps its own offer
    // alive until its pump completes); then the new selection takes
    // over. A null offer is the selection going away entirely.
    self->selection_offer_ = nullptr;
    self->retire_superseded_offers();
    self->selection_offer_ = offer;
}

void ClipboardCallbacks::motion(void* data, wl_data_device*,
                                std::uint32_t, wl_fixed_t x, wl_fixed_t y) {
    auto* self = static_cast<ClipboardChannel*>(data);
    if (self->drag_ != nullptr) {
        self->drag_->on_motion(wl_fixed_to_double(x),
                               wl_fixed_to_double(y));
    }
}

void ClipboardCallbacks::enter(void* data, wl_data_device*,
                               std::uint32_t serial, wl_surface* surface,
                               wl_fixed_t x, wl_fixed_t y,
                               wl_data_offer* offer) {
    auto* self = static_cast<ClipboardChannel*>(data);
    if (offer != nullptr) {
        // Accept the transfer MIME type of the entered drag (the target
        // can receive the drop); a null-MIME accept would reject the
        // intended drag outright. The offer's announced types arrive
        // with the enter round; the first supported type serves.
        const wl_data_offer* const entered = offer;
        const auto tracked = std::find_if(
            self->live_offers_.begin(), self->live_offers_.end(),
            [entered](const TrackedOffer& candidate) {
                return candidate.offer == entered;
            });
        if (tracked != self->live_offers_.end()) {
            for (const std::string& mime : drop_mime_types()) {
                if (std::find(tracked->mimes.begin(), tracked->mimes.end(),
                              mime) != tracked->mimes.end()) {
                    wl_data_offer_accept(offer, serial, mime.c_str());
                    break;
                }
            }
        }
    }
    if (self->drag_ != nullptr) {
        self->drag_->on_enter(surface, offer, wl_fixed_to_double(x),
                              wl_fixed_to_double(y));
    }
}

void ClipboardCallbacks::drop(void* data, wl_data_device*) {
    auto* self = static_cast<ClipboardChannel*>(data);
    if (self->drag_ != nullptr) {
        self->drag_->on_drop();
    }
}

void ClipboardCallbacks::leave(void* data, wl_data_device*) {
    auto* self = static_cast<ClipboardChannel*>(data);
    // The offer stays alive: the compositor reuses the same object when
    // the drag re-enters one of our surfaces (destroying at leave would
    // leave a dangling proxy for the next enter). It retires when a new
    // data_offer supersedes it.
    if (self->drag_ != nullptr) {
        self->drag_->on_leave();
    }
}

void ClipboardCallbacks::target(void*, wl_data_source*, const char*) {
    // The negotiated MIME type is informational; the serving side can
    // always produce the offered text payload.
}

void ClipboardCallbacks::send(void* data, wl_data_source*, const char*,
                              int fd) {
    auto* self = static_cast<ClipboardChannel*>(data);
    self->serve_payload(fd, self->source_payload_);
}

void ClipboardCallbacks::cancelled(void* data, wl_data_source* source) {
    auto* self = static_cast<ClipboardChannel*>(data);
    if (self->source_ == source) {
        wl_data_source_destroy(source);
        self->source_ = nullptr;
        self->selection_owned_ = false;
    }
}

void ClipboardCallbacks::offer_mime(void* data, wl_data_offer*,
                                    const char* mime_type) {
    auto* self = static_cast<ClipboardChannel*>(data);
    if (mime_type != nullptr && !self->live_offers_.empty()) {
        self->live_offers_.back().mimes.push_back(mime_type);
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
      drag_(other.drag_),
      source_(other.source_),
      source_mime_types_(std::move(other.source_mime_types_)),
      source_payload_(std::move(other.source_payload_)),
      selection_owned_(other.selection_owned_),
      live_offers_(std::move(other.live_offers_)),
      selection_offer_(other.selection_offer_),
      read_offer_(other.read_offer_),
      target_offer_(other.target_offer_),
      read_completion_(std::move(other.read_completion_)),
      target_completion_(std::move(other.target_completion_)) {
    other.device_ = nullptr;
    other.source_ = nullptr;
    other.selection_offer_ = nullptr;
    other.read_offer_ = nullptr;
    other.target_offer_ = nullptr;
    other.selection_owned_ = false;
    other.drag_ = nullptr;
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
    target_pump_.reset();
    for (const TrackedOffer& tracked : live_offers_) {
        wl_data_offer_destroy(tracked.offer);
    }
    live_offers_.clear();
    if (source_ != nullptr) {
        wl_data_source_destroy(source_);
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
    if (target_pump_ != nullptr && target_pump_->is_done()) {
        target_pump_.reset();
    }
    retire_superseded_offers();
}

void ClipboardChannel::retire_superseded_offers() {
    // An offer stays alive while it is the current selection, the drag's
    // entered target, the object of an in-flight receive, or the newest
    // announced candidate; every other tracked offer retires. The set
    // stays bounded: one per role plus the in-flight ones.
    live_offers_.erase(
        std::remove_if(live_offers_.begin(), live_offers_.end(),
                       [this](const TrackedOffer& tracked) {
                           if (tracked.offer == selection_offer_ ||
                               tracked.offer == read_offer_ ||
                               tracked.offer == target_offer_ ||
                               tracked.offer == current_offer_ ||
                               (drag_ != nullptr &&
                                tracked.offer == drag_->target_offer_)) {
                               return false;
                           }
                           wl_data_offer_destroy(tracked.offer);
                           return true;
                       }),
        live_offers_.end());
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
    if (source_ != nullptr) {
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
    if (read_pump_ != nullptr || read_completion_ != nullptr ||
        target_pump_ != nullptr || target_completion_ != nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "request_read: a bounded transfer is already pending"));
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
    const wl_data_offer* const chosen_offer = selection_offer_;
    auto mimes = std::find_if(
        live_offers_.begin(), live_offers_.end(),
        [chosen_offer](const TrackedOffer& tracked) {
            return tracked.offer == chosen_offer;
        });
    if (mimes == live_offers_.end()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "request_read: the selection offer is no longer tracked"));
    }
    std::string chosen;
    for (const std::string& accept : accept_mime_types) {
        if (std::find(mimes->mimes.begin(), mimes->mimes.end(), accept) !=
            mimes->mimes.end()) {
            chosen = accept;
            break;
        }
    }
    if (chosen.empty()) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "request_read: none of the accepted MIME types is offered"));
    }
    receive_offer_payload(selection_offer_, {chosen},
                          std::move(completion));
    return {};
}

void ClipboardChannel::receive_offer_payload(
    wl_data_offer* offer, const std::vector<std::string>& mime_types,
    std::function<void(Result<Payload>)> completion) {
    if (offer == nullptr || completion == nullptr) {
        if (completion != nullptr) {
            completion(std::unexpected(Error(
                ErrorCode::InvalidArgument,
                "receive_offer_payload: an offer and a completion are "
                "required")));
        }
        return;
    }
    if (read_pump_ != nullptr || target_pump_ != nullptr) {
        completion(std::unexpected(Error(
            ErrorCode::InvalidState,
            "receive_offer_payload: a bounded transfer is already "
            "pending")));
        return;
    }
    const wl_data_offer* const chosen_offer = offer;
    auto mimes = std::find_if(
        live_offers_.begin(), live_offers_.end(),
        [chosen_offer](const TrackedOffer& tracked) {
            return tracked.offer == chosen_offer;
        });
    if (mimes == live_offers_.end()) {
        completion(std::unexpected(Error(
            ErrorCode::InvalidState,
            "receive_offer_payload: the offer is no longer tracked")));
        return;
    }
    std::string chosen;
    for (const std::string& accept : mime_types) {
        if (std::find(mimes->mimes.begin(), mimes->mimes.end(), accept) !=
            mimes->mimes.end()) {
            chosen = accept;
            break;
        }
    }
    if (chosen.empty()) {
        completion(std::unexpected(Error(
            ErrorCode::Unsupported,
            "receive_offer_payload: none of the accepted MIME types is "
            "offered")));
        return;
    }
    ReceivePipe pipe;
    if (!pipe.create()) {
        completion(std::unexpected(Error(
            ErrorCode::NativeFailure,
            "receive_offer_payload: the receive pipe could not be "
            "created")));
        return;
    }
    wl_data_offer_receive(offer, chosen.c_str(), pipe.write_end);
    const bool selection_read = (offer == selection_offer_);
    if (selection_read) {
        read_offer_ = offer;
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
    } else {
        target_offer_ = offer;
        target_completion_ = std::move(completion);
        target_pump_ = std::make_unique<DataPump>(
            *loop_, pipe.read_end, /*reading=*/true, "",
            [this, mime = chosen](Result<std::string> payload) {
                if (payload.has_value()) {
                    finish_target_receive(
                        Payload{mime, std::move(*payload)});
                } else {
                    finish_target_receive(
                        std::unexpected(payload.error()));
                }
            });
    }
    // Ownership contract of wl_data_offer_receive: the write end belongs
    // to the compositor; close this side's reference now. The pump owns
    // the read end and closes it at its completion.
    ::close(pipe.write_end);
}

void ClipboardChannel::serve_payload(int fd, const std::string& payload) {
    if (loop_ == nullptr) {
        if (fd >= 0) {
            ::close(fd);
        }
        return;
    }
    if (fd < 0) {
        return;
    }
    serve_pumps_.push_back(std::make_unique<DataPump>(
        *loop_, fd, /*reading=*/false, payload,
        [](Result<std::string>) {}));
}

void ClipboardChannel::finish_read(Result<Payload> payload) {
    if (read_offer_ != nullptr) {
        // The same exactly-once discipline: the destroyed offer leaves
        // the registry in the same iteration, so no stale address stays
        // listed for a later comparison.
        const wl_data_offer* const finished = read_offer_;
        live_offers_.erase(
            std::remove_if(live_offers_.begin(), live_offers_.end(),
                           [finished](const TrackedOffer& tracked) {
                               return tracked.offer == finished;
                           }),
            live_offers_.end());
        wl_data_offer_destroy(read_offer_);
        read_offer_ = nullptr;
        retire_superseded_offers();
    }
    if (read_completion_) {
        auto completion = std::move(read_completion_);
        read_completion_ = nullptr;
        completion(std::move(payload));
    }
}

void ClipboardChannel::finish_target_receive(Result<Payload> payload) {
    if (target_offer_ != nullptr) {
        // Exactly-once destruction with same-iteration removal from the
        // registry: a destroyed offer never stays listed (its address
        // would be compared against later offers and the list would grow
        // without bound). The drag's own target pointer clears through
        // the leave/cancel that follows the drop.
        const wl_data_offer* const finished = target_offer_;
        live_offers_.erase(
            std::remove_if(live_offers_.begin(), live_offers_.end(),
                           [finished](const TrackedOffer& tracked) {
                               return tracked.offer == finished;
                           }),
            live_offers_.end());
        wl_data_offer_destroy(target_offer_);
        target_offer_ = nullptr;
        if (drag_ != nullptr && drag_->target_offer_ == finished) {
            drag_->target_offer_ = nullptr;
        }
        retire_superseded_offers();
    }
    if (target_completion_) {
        auto completion = std::move(target_completion_);
        target_completion_ = nullptr;
        completion(std::move(payload));
    }
}

} // namespace fluido::linux_host
