// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the appearance preference discovery
// (ARCHITECTURE.txt section 9.2). The color-scheme preference of the
// XDG desktop portal (org.freedesktop.portal.Desktop Settings) is the
// supported cross-desktop source; a session without the portal keeps the
// deterministic default and reports the absence honestly. There is no
// standard Linux protocol for the accent/contrast/transparency/motion
// preferences in this phase; they stay the explicit defaults
// (IMPLEMENTATION.txt section 12.1).

#include <cstdint>
#include <functional>

#include <fluido/appearance/preferences.hpp>
#include <fluido/foundation/error.hpp>

#include "glib_dispatch.hpp"

typedef struct _GDBusConnection GDBusConnection;
typedef char gchar; // glib's exact typedef (glibconfig.h)
typedef unsigned int guint;
typedef void* gpointer;
typedef struct _GVariant GVariant;

namespace fluido::linux_host {

class LinuxPreferences {
public:
    // The observed state of the preference source.
    struct State {
        ColorAppearance appearance = ColorAppearance::System;
        bool portal_available = false;
        bool subscribed = false;
    };

    LinuxPreferences() = default;
    LinuxPreferences(LinuxPreferences&&) noexcept;
    LinuxPreferences& operator=(LinuxPreferences&&) noexcept;
    ~LinuxPreferences();

    // Reads the portal color-scheme once and subscribes to changes on
    // the session bus - on the platform's GLib dispatch worker, whose
    // main context the subscription's connection dispatches on (a
    // Wayland-hosted application never iterates a GLib context
    // itself; without the worker the portal's SettingChanged signals
    // would never arrive). Unavailable services leave the deterministic
    // default; the change callback runs on the worker thread and must
    // post into the runtime's owner thread.
    [[nodiscard]] Result<void> start(
        GlibDispatch& bus_dispatch,
        std::function<void(ColorAppearance)> on_change);

    const State& state() const noexcept { return state_; }
    ColorAppearance resolved_appearance() const noexcept {
        return state_.appearance;
    }

    void stop();

private:
    // GDBus signal trampoline (the gpointer is this adapter).
    static void on_color_scheme_changed_static(GDBusConnection*,
                                               const gchar* sender,
                                               const gchar* path,
                                               const gchar* interface,
                                               const gchar* signal,
                                               GVariant* parameters,
                                               gpointer self);
    void on_color_scheme_changed(GDBusConnection*, const gchar*,
                                 const gchar*, GVariant* parameters);
    State state_{};
    GDBusConnection* connection_ = nullptr;
    std::function<void(ColorAppearance)> on_change_;
    guint subscription_id_ = 0;
};

} // namespace fluido::linux_host
