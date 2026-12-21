// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux/atspi header: the GDBus AT-SPI2 provider of the
// process (ARCHITECTURE.txt section 9.2, IMPLEMENTATION.txt section 12.3).
// One adapter owns the accessibility bus connection, the application root
// (org.a11y.atspi.Application + Accessible at the root path), its
// registration through org.a11y.atspi.Socket.Embed with the registry, and
// one served object per live semantic node under every window's
// snapshot. The interface signatures follow the official protocol
// definitions recorded in research/linux.txt (AT-SPI2-PROVIDER-CONTRACTS;
// GetState returns the protocol's au array). Only the interfaces the
// semantic model supports are served; nothing unadvertised registers.
//
// Threading: publish() runs on the owner thread (the host's semantic
// publication). GDBus method/property calls arrive on the bus worker
// thread and read the immutable committed table under a short lock; no
// handler blocks the UI thread and every action request routes through
// the dispatch callback (the application posts it to the runtime's owner
// thread), never a synthetic input event.

#include <cstdint>

#include "../glib_dispatch.hpp"
#include <functional>
#include <memory>
#include <string>

#include <fluido/accessibility/semantics.hpp>
#include <fluido/foundation/error.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>

typedef struct _GDBusConnection GDBusConnection;

namespace fluido::linux_host::atspi {

class AtspiAdapter {
public:
    // The application's checked action routing: validates the target
    // against the current snapshot and runs the live view's supported
    // action path on the owner thread. Called from the bus worker
    // thread; the implementation must be thread-safe (the application
    // posts to the Runtime).
    using ActionDispatch =
        std::function<void(SurfaceId, const AccessibilityAction&)>;

    struct Options {
        std::string application_name = "Fluido";
        std::string toolkit_name = "Fluido";
        std::string toolkit_version = "0.1";
        // The locale the GetLocale method reports.
        std::string locale = "C";
    };

    // Out-of-line constructor and destructor: the Impl is a private
    // incomplete type here (defined in adapter.cpp).
    AtspiAdapter();
    AtspiAdapter(const AtspiAdapter&) = delete;
    AtspiAdapter& operator=(const AtspiAdapter&) = delete;
    ~AtspiAdapter();

    // Connects to the accessibility bus (the AT_SPI_BUS_ADDRESS of the
    // session, the org.a11y.Bus GetAddress result, or the session bus
    // itself), registers the application root and embeds it into the
    // registry socket - on the platform's GLib dispatch worker: the
    // connection is created with the worker's main context as its
    // thread default, so the served interfaces dispatch there (a
    // Wayland-hosted application never iterates a GLib context
    // itself). An absent bus or registry leaves the adapter inactive
    // with an explicit error: honest absence, never a fake
    // registration (IMPLEMENTATION.txt section 12.3). The vtable
    // callbacks run on the worker thread; the checked action dispatch
    // crosses to the runtime's owner thread.
    [[nodiscard]] Result<void> start(GlibDispatch& bus_dispatch,
                                      Options options,
                                      ActionDispatch dispatch);

    // Unregisters every object and releases the connection; absent
    // services survive restart, and publish() after stop() is a no-op.
    void stop();

    bool active() const noexcept;

    // The host's publication of one surface's committed snapshot
    // (ARCHITECTURE.txt section 6.3): registers the surface's nodes as
    // served objects, retracts the removed ones, updates the survivors
    // and emits the protocol's change events for the delta. The delta
    // drives the events; the snapshot is the new committed table.
    void publish(SurfaceId surface, const SemanticSnapshot& snapshot,
                 const SemanticDelta& delta);

    // Retracts one surface's whole subtree (window close).
    void retract(SurfaceId surface);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido::linux_host::atspi
