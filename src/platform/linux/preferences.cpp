// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "preferences.hpp"

#include <gio/gio.h>

#include <utility>

namespace fluido::linux_host {

LinuxPreferences::LinuxPreferences(LinuxPreferences&& other) noexcept
    : state_(other.state_),
      connection_(other.connection_),
      on_change_(std::move(other.on_change_)),
      subscription_id_(other.subscription_id_) {
    other.connection_ = nullptr;
    other.subscription_id_ = 0;
    other.state_ = State{};
}

LinuxPreferences& LinuxPreferences::operator=(
    LinuxPreferences&& other) noexcept {
    if (this != &other) {
        this->~LinuxPreferences();
        new (this) LinuxPreferences(std::move(other));
    }
    return *this;
}

LinuxPreferences::~LinuxPreferences() {
    stop();
}

void LinuxPreferences::stop() {
    if (connection_ != nullptr && subscription_id_ != 0) {
        g_dbus_connection_signal_unsubscribe(connection_,
                                             subscription_id_);
        subscription_id_ = 0;
    }
    state_.subscribed = false;
    if (connection_ != nullptr) {
        g_dbus_connection_close_sync(connection_, nullptr, nullptr);
        g_object_unref(connection_);
        connection_ = nullptr;
    }
}

namespace {

// The portal color-scheme values (the XDG desktop portal specification:
// 0 no preference, 1 prefer dark, 2 prefer light).
ColorAppearance appearance_of_variant(GVariant* value) {
    if (value == nullptr) {
        return ColorAppearance::System;
    }
    const std::uint32_t scheme =
        g_variant_is_of_type(value, G_VARIANT_TYPE_UINT32)
            ? g_variant_get_uint32(value)
            : 0;
    if (scheme == 1) {
        return ColorAppearance::Dark;
    }
    if (scheme == 2) {
        return ColorAppearance::Light;
    }
    return ColorAppearance::System;
}

} // namespace

Result<void> LinuxPreferences::start(
    GlibDispatch& bus_dispatch,
    std::function<void(ColorAppearance)> on_change) {
    on_change_ = std::move(on_change);

    // The portal's Settings interface lives on the session bus
    // (org.freedesktop.portal.Desktop); without it the deterministic
    // default stays and the state records the honest absence. The
    // connection is created on the GLib dispatch worker so the
    // subscription's signals dispatch there.
    GError* error = nullptr;
    GDBusConnection* connection = nullptr;
    const bool ran = bus_dispatch.run_sync([&] {
        error = nullptr;
        connection = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
    });
    if (!ran || connection == nullptr) {
        if (error != nullptr) {
            g_error_free(error);
        }
        return {};
    }
    connection_ = connection;

    GVariant* reply = g_dbus_connection_call_sync(
        connection, "org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop",
        "org.freedesktop.portal.Settings", "ReadOne",
        g_variant_new("(ss)", "org.freedesktop.appearance", "color-scheme"),
        G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &error);
    if (reply != nullptr) {
        GVariant* value = nullptr;
        g_variant_get(reply, "(v)", &value);
        state_.appearance = appearance_of_variant(value);
        state_.portal_available = true;
        g_variant_unref(value);
        g_variant_unref(reply);
    } else if (error != nullptr) {
        g_error_free(error);
    }

    if (state_.portal_available) {
        subscription_id_ = g_dbus_connection_signal_subscribe(
            connection, "org.freedesktop.portal.Desktop", nullptr,
            "SettingChanged", "/org/freedesktop/portal/desktop", nullptr,
            G_DBUS_SIGNAL_FLAGS_NONE, &LinuxPreferences::
                                         on_color_scheme_changed_static,
            this, nullptr);
        state_.subscribed = subscription_id_ != 0;
    }
    return {};
}

// static
void LinuxPreferences::on_color_scheme_changed_static(
    GDBusConnection*, const gchar* sender, const gchar* path,
    const gchar* interface, const gchar* signal, GVariant* parameters,
    gpointer self) {
    (void)sender;
    (void)path;
    (void)interface;
    (void)signal;
    static_cast<LinuxPreferences*>(self)->on_color_scheme_changed(
        nullptr, nullptr, nullptr, parameters);
}

void LinuxPreferences::on_color_scheme_changed(GDBusConnection*,
                                               const gchar*, const gchar*,
                                               GVariant* parameters) {
    // SettingChanged(namespace, key, value): only the appearance's
    // color-scheme participates in this phase.
    if (parameters == nullptr) {
        return;
    }
    const gchar* namespace_name = nullptr;
    const gchar* key = nullptr;
    GVariant* value = nullptr;
    g_variant_get(parameters, "(&s&sv)", &namespace_name, &key, &value);
    const bool ours =
        g_strcmp0(namespace_name, "org.freedesktop.appearance") == 0 &&
        g_strcmp0(key, "color-scheme") == 0;
    if (!ours) {
        g_variant_unref(value);
        return;
    }
    state_.appearance = appearance_of_variant(value);
    g_variant_unref(value);
    if (on_change_) {
        on_change_(state_.appearance);
    }
}

} // namespace fluido::linux_host
