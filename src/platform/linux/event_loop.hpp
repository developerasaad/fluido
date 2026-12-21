// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the Wayland event loop of the process
// (ARCHITECTURE.txt section 9.2). One loop drives one display: the correct
// prepare_read/read_events/cancel_read/flush sequence, a wake channel for
// cross-thread posted work (the Runtime's on_post_wake installs it),
// watched nonblocking file descriptors (the clipboard transfers) and
// deadline timers (keyboard repeat). The loop never spins at a fixed rate:
// the poll timeout comes from the caller's next deadline (a FrameSchedule
// deadline or an explicit block).

#include <cstdint>
#include <functional>
#include <vector>

#include <fluido/foundation/time.hpp>

#include "display.hpp"

namespace fluido::linux_host {

// The host's monotonic clock (CLOCK_MONOTONIC): the framework's
// MonotonicTime base of the native application loop (event timestamps,
// frame request times and the keyboard repeat deadlines all derive from
// this one clock; its epoch is this process's kernel clock, not the
// compositor's millisecond event times).
[[nodiscard]] MonotonicTime monotonic_now() noexcept;

class WaylandEventLoop {
public:
    // Events a watched fd waits for.
    enum class Events : std::uint8_t { Readable, Writable };

    WaylandEventLoop() = default;
    WaylandEventLoop(WaylandEventLoop&&) noexcept;
    WaylandEventLoop& operator=(WaylandEventLoop&&) noexcept;
    ~WaylandEventLoop();

    // Attaches the loop to the connected display (the display outlives the
    // loop) and creates the wake channel.
    [[nodiscard]] Result<void> attach(WaylandDisplay* display);

    // The wake function handed to RuntimeOptions::on_post_wake; safe from
    // any thread.
    void wake();

    // One iteration: flushes pending requests, dispatches ready events and
    // watches fds for up to `timeout_ms` (a negative value blocks until
    // something is ready). Returns false when the connection is lost.
    // `deadline_ms` receives nothing; the caller computed the timeout from
    // its own FrameSchedule deadlines.
    [[nodiscard]] bool dispatch_once(int timeout_ms);

    // Watched fds: the callback runs (level-triggered) while the condition
    // holds; the callback returning Watch stays, WatchRemove unregisters.
    enum class Watch : std::uint8_t { Keep, Remove };

    void add_fd(int fd, Events events,
                std::function<Watch(Events)> callback);
    void remove_fd(int fd);

    WaylandDisplay* display() const noexcept { return display_; }

private:
    struct Watched {
        int fd = -1;
        Events events = Events::Readable;
        std::function<Watch(Events)> callback;
    };

    void close_channel();

    WaylandDisplay* display_ = nullptr;
    int wake_fd_ = -1;
    std::vector<Watched> watched_;
    bool lost_ = false;
};

} // namespace fluido::linux_host
