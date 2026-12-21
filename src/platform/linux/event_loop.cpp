// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE // eventfd flags are a glibc extension
#endif

#include "event_loop.hpp"

#include <ctime>

#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <wayland-client.h>

#include <cerrno>
#include <cstring>
#include <utility>

namespace fluido::linux_host {

MonotonicTime monotonic_now() noexcept {
    timespec now;
    ::clock_gettime(CLOCK_MONOTONIC, &now);
    return MonotonicTime::from_nanoseconds(
        std::int64_t(now.tv_sec) * 1'000'000'000 + now.tv_nsec);
}

WaylandEventLoop::WaylandEventLoop(WaylandEventLoop&& other) noexcept
    : display_(other.display_),
      wake_fd_(other.wake_fd_),
      watched_(std::move(other.watched_)),
      lost_(other.lost_) {
    other.display_ = nullptr;
    other.wake_fd_ = -1;
    other.watched_.clear();
    other.lost_ = false;
}

WaylandEventLoop& WaylandEventLoop::operator=(
    WaylandEventLoop&& other) noexcept {
    if (this != &other) {
        this->~WaylandEventLoop();
        new (this) WaylandEventLoop(std::move(other));
    }
    return *this;
}

WaylandEventLoop::~WaylandEventLoop() {
    close_channel();
    watched_.clear();
}

void WaylandEventLoop::close_channel() {
    if (wake_fd_ >= 0) {
        ::close(wake_fd_);
        wake_fd_ = -1;
    }
}

Result<void> WaylandEventLoop::attach(WaylandDisplay* display) {
    if (display == nullptr || display->get() == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "WaylandEventLoop::attach: a connected display is required"));
    }
    if (display_ != nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "WaylandEventLoop::attach: the loop is already attached"));
    }
    // eventfd: the cross-thread wake of Runtime::post (the documented
    // prepare/read/dispatch/wake contract of ARCHITECTURE.txt section 9.2).
    wake_fd_ = ::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (wake_fd_ < 0) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "WaylandEventLoop::attach: eventfd creation failed: " +
                std::string(std::strerror(errno))));
    }
    display_ = display;
    return {};
}

void WaylandEventLoop::wake() {
    if (wake_fd_ < 0) {
        return;
    }
    const std::uint64_t one = 1;
    // A full counter is not an error: the wake is already pending and the
    // draining read below resets it.
    (void)::write(wake_fd_, &one, sizeof(one));
}

void WaylandEventLoop::add_fd(int fd, Events events,
                              std::function<Watch(Events)> callback) {
    for (Watched& entry : watched_) {
        if (entry.fd == fd) {
            entry.events = events;
            entry.callback = std::move(callback);
            return;
        }
    }
    Watched entry;
    entry.fd = fd;
    entry.events = events;
    entry.callback = std::move(callback);
    watched_.push_back(std::move(entry));
}

void WaylandEventLoop::remove_fd(int fd) {
    for (std::size_t i = 0; i < watched_.size(); ++i) {
        if (watched_[i].fd == fd) {
            watched_.erase(watched_.begin() +
                            static_cast<std::ptrdiff_t>(i));
            return;
        }
    }
}

bool WaylandEventLoop::dispatch_once(int timeout_ms) {
    if (display_ == nullptr || display_->get() == nullptr || lost_) {
        return false;
    }
    wl_display* display = display_->get();
    if (display_->lost()) {
        lost_ = true;
        return false;
    }

    // Events already queued by the last read cycle run before the next
    // blocking wait; a display error at this point is terminal.
    if (wl_display_dispatch_pending(display) < 0) {
        lost_ = true;
        return false;
    }
    if (display_->lost()) {
        lost_ = true;
        return false;
    }

    // Reserve the read slot of the documented prepare/read/cancel
    // sequence; a nonzero result means queued events still exist, which
    // dispatch_pending handled above, so try once more without blocking.
    if (wl_display_prepare_read(display) != 0) {
        if (wl_display_dispatch_pending(display) < 0) {
            lost_ = true;
            return false;
        }
        return !display_->lost();
    }

    constexpr int kMaxPoll = 64;
    pollfd fds[kMaxPoll];
    std::size_t watched_slot[kMaxPoll];
    int count = 0;

    int wake_slot = -1;
    if (wake_fd_ >= 0) {
        wake_slot = count;
        fds[count] = {wake_fd_, POLLIN, 0};
        watched_slot[count] = static_cast<std::size_t>(-1);
        ++count;
    }
    // The display fd is polled while its read reservation is held.
    const int display_slot = count;
    fds[count] = {wl_display_get_fd(display), POLLIN, 0};
    watched_slot[count] = static_cast<std::size_t>(-2);
    ++count;

    std::vector<int> removals;
    for (std::size_t i = 0; i < watched_.size() && count < kMaxPoll; ++i) {
        const short mask = watched_[i].events == Events::Readable
                               ? static_cast<short>(POLLIN)
                               : static_cast<short>(POLLOUT);
        fds[count] = {watched_[i].fd, mask, 0};
        watched_slot[count] = i;
        ++count;
    }

    // Send this iteration's requests before waiting; the compositor cannot
    // answer an unflushed commit.
    if (wl_display_flush(display) < 0 && errno != EAGAIN) {
        wl_display_cancel_read(display);
        lost_ = true;
        return false;
    }

    const int ready = ::poll(fds, static_cast<nfds_t>(count), timeout_ms);
    if (ready < 0) {
        wl_display_cancel_read(display);
        if (errno == EINTR) {
            return true; // a signal is not a connection loss
        }
        lost_ = true;
        return false;
    }

    bool read_events = false;
    if ((fds[display_slot].revents & POLLIN) != 0) {
        if (wl_display_read_events(display) < 0) {
            lost_ = true;
            return false;
        }
        read_events = true;
    } else {
        // No display events within the timeout: release the reservation
        // (another reader may proceed).
        wl_display_cancel_read(display);
    }

    for (int i = 0; i < count; ++i) {
        if (fds[i].revents == 0) {
            continue;
        }
        const std::size_t slot = watched_slot[i];
        if (slot == static_cast<std::size_t>(-1)) {
            // The wake channel: drain the counter so one drain clears
            // every accumulated wake.
            std::uint64_t drained = 0;
            (void)::read(wake_fd_, &drained, sizeof(drained));
        } else if (slot < watched_.size()) {
            Watched& watched = watched_[slot];
            if (watched.callback == nullptr) {
                continue;
            }
            const Events happened =
                watched.events == Events::Writable
                    ? Events::Writable
                    : Events::Readable;
            if (watched.callback(happened) == Watch::Remove) {
                removals.push_back(watched.fd);
            }
        }
    }
    for (const int fd : removals) {
        remove_fd(fd);
    }

    if (read_events && wl_display_dispatch_pending(display) < 0) {
        lost_ = true;
        return false;
    }
    if (display_->lost()) {
        lost_ = true;
        return false;
    }
    return true;
}

} // namespace fluido::linux_host
