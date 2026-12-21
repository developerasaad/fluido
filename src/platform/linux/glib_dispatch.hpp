// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// The GLib main-context worker of the platform domain: the one thread
// that dispatches the platform's GDBus connections. A Fluido application
// hosts a Wayland event loop, not a GLib loop, and a GDBus connection
// delivers incoming method calls and signals through the GLib main
// context it was created on - without an iterating context the provider
// would send but never serve (the phase 6 accessibility validation
// caught exactly that: the embed handshake succeeded while the served
// tree never answered the independent client). The adapters create
// their bus connections on this worker's context and dispatch there;
// their callbacks cross into the runtime's owner thread only through
// the established posted-work seams.

#include <functional>
#include <memory>

#include <fluido/foundation/error.hpp>

typedef struct _GMainContext GMainContext;

namespace fluido::linux_host {

class GlibDispatch {
public:
    GlibDispatch();
    ~GlibDispatch();
    GlibDispatch(const GlibDispatch&) = delete;
    GlibDispatch& operator=(const GlibDispatch&) = delete;

    // Starts the worker thread with its own main context. Idempotent.
    [[nodiscard]] Result<void> start();

    // Quits the worker's loop, wakes every pending caller and joins the
    // thread. Idempotent; safe to call from a posted callback.
    void stop();

    // True while the worker's loop is running.
    bool running() const noexcept;

    // Runs fn on the worker thread and waits for it. The GDBus calls
    // inside fn run with the worker's context as the thread-default,
    // so connections created there dispatch on the worker. Returns false
    // when the worker is not running (nothing ran in that case).
    [[nodiscard]] bool run_sync(const std::function<void()>& fn);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido::linux_host
