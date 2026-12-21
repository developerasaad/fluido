#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

"""Independent AT-SPI client of the Phase 6 accessibility suite.

A separate bus client process speaking the raw GDBus protocol (no Fluido
library, no typelib): it resolves the accessibility bus through
org.a11y.Bus, embeds into the registry's desktop like a real screen
reader would discover applications, finds the native Fluido application
fixture by name, then:

  - enumerates the application root, its window and the panel subtree
    (the committed semantic tree of a real compositor-presented
    application, not an in-process mock);
  - queries roles (the numeric enum of the pinned protocol), states
    (the au array contract), names and bounds through the served
    interfaces;
  - introspects one object's served interface list and verifies the
    GetState signature (au) against the official protocol shape;
  - subscribes to the item's live ChildrenChanged event, invokes
    DoAction (activate) and observes the real event of the action's
    tree mutation, and issues GrabFocus through Component.

Exit code 0: every verification passed; nonzero: a precise failure.
"""

import os
import sys
import time

import gi

gi.require_version("GLib", "2.0")
gi.require_version("Gio", "2.0")
from gi.repository import GLib, Gio  # noqa: E402

FAILURES = []
APP_NAME = "Fluido"
ATSPI = "org.a11y.atspi"


def check(name, condition, detail=""):
    if condition:
        print(f"atspi_client: PASS {name}")
    else:
        print(f"atspi_client: FAIL {name} {detail}")
        FAILURES.append(name)


def call(bus, destination, path, interface, method, parameters=None,
         reply=""):
    return bus.call_sync(destination, path, interface, method, parameters,
                         GLib.VariantType(reply),
                         Gio.DBusCallFlags.NONE, -1, None)


def get_string(bus, name, path, property="Name"):
    # The official AT-SPI contract exposes the accessible name and
    # description as PROPERTIES (org.freedesktop.DBus.Properties.Get on
    # org.a11y.atspi.Accessible; both the 2.56 and 2.58 interface XML
    # declare no GetName method). This is exactly the route the real
    # at-spi C API and screen readers use.
    value = call(bus, name, path, "org.freedesktop.DBus.Properties",
                 "Get", GLib.Variant("(ss)", (f"{ATSPI}.Accessible",
                                                property)),
                 "(v)").unpack()[0]
    return value.unpack() if isinstance(value, GLib.Variant) else value


def children_of(bus, name, path):
    return call(bus, name, path, f"{ATSPI}.Accessible", "GetChildren",
                None, "(a(so))").unpack()[0]


def find_bus_address():
    environment = os.environ.get("AT_SPI_BUS_ADDRESS")
    if environment:
        return environment
    session = Gio.bus_get_sync(Gio.BusType.SESSION, None)
    return call(session, "org.a11y.Bus", "/org/a11y/bus",
                "org.a11y.Bus", "GetAddress", None, "(s)").unpack()[0]


def find_fluido_app(bus, deadline_seconds=20.0):
    """The registry's desktop: the Fluido fixture application."""
    deadline = time.monotonic() + deadline_seconds
    members_seen = []
    errors = []
    while time.monotonic() < deadline:
        desktop = call(bus, f"{ATSPI}.Registry",
                       "/org/a11y/atspi/accessible/root",
                       f"{ATSPI}.Accessible", "GetChildren", None,
                       "(a(so))").unpack()[0]
        if members_seen != desktop:
            members_seen = desktop
            print(f"atspi_client: desktop now holds {len(desktop)} "
                  f"member(s): {desktop}")
        for name, path in desktop:
            try:
                if get_string(bus, name, path) == APP_NAME:
                    return (name, path)
            except GLib.Error as error:
                # A member whose name query failed: the real evidence,
                # not a silent skip (a provider that never dispatches
                # incoming calls looks exactly like this).
                errors.append(f"{name}{path}: {error.message}")
                print(f"atspi_client: member query failed: "
                      f"{name}{path}: {error.message}")
        time.sleep(0.25)
    if errors:
        print("atspi_client: the desktop held member(s) whose queries "
              "failed (a served interface that never answers incoming "
              "calls looks exactly like this)")
    else:
        print("atspi_client: the desktop stayed empty (the embed "
              "never registered the application)")
    return None


def main():
    address = find_bus_address()
    if not address:
        print("atspi_client: no accessibility bus")
        return 2
    bus = Gio.DBusConnection.new_for_address_sync(
        address,
        Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT |
        Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION,
        None, None)

    # --- The registry's desktop: the fixture application. ----------------
    app = find_fluido_app(bus)
    check("registry-enumeration", app is not None,
          "the Fluido application never appeared on the registry's "
          "desktop")
    if app is None:
        return 1
    app_name, app_path = app

    # --- The application root's own interface contract. -----------------
    role = call(bus, app_name, app_path, f"{ATSPI}.Accessible",
                "GetRole", None, "(u)").unpack()[0]
    check("application-role", role == 75, f"role value: {role}")

    role_name = call(bus, app_name, app_path, f"{ATSPI}.Accessible",
                     "GetRoleName", None, "(s)").unpack()[0]
    check("application-role-name", role_name == "application", role_name)

    # The GetState signature: the au array contract (the historical
    # wrong (uu) tuple must never appear).
    states = call(bus, app_name, app_path, f"{ATSPI}.Accessible",
                  "GetState", None, "(au)").unpack()[0]
    check("getstate-signature", True, f"au array: {states}")
    check("getstate-enabled", 8 in states, f"states: {states}")

    interfaces = call(bus, app_name, app_path, f"{ATSPI}.Accessible",
                     "GetInterfaces", None, "(as)").unpack()[0]
    check("application-interfaces",
          f"{ATSPI}.Accessible" in interfaces and
          f"{ATSPI}.Application" in interfaces,
          f"{interfaces}")

    # --- The application's GetLocale. -------------------------------------
    locale = call(bus, app_name, app_path, f"{ATSPI}.Application",
                  "GetLocale", GLib.Variant("(u)", (0,)), "(s)"
                  ).unpack()[0]
    check("application-locale", locale == "C", locale)

    # --- The served window root, then its content subtree. -----------------
    # The application root's children are the windows' semantic roots
    # (the committed snapshot of each published surface; the publication
    # follows the compositor's real frame, so the walk retries).
    item = None
    root_children = []
    deadline = time.monotonic() + 15.0
    while time.monotonic() < deadline and item is None:
        root_children = children_of(bus, app_name, app_path)
        for level_name, level_path in root_children:
            for child_name, child_path in children_of(bus, level_name,
                                                      level_path):
                if get_string(bus, child_name, child_path) == \
                        "Fluido item":
                    item = (child_name, child_path)
                    break
            if item is not None:
                break
        if item is None:
            time.sleep(0.1)
    check("served-tree-enumerated", item is not None,
          f"the served subtree never exposed the Fluido item "
          f"(root children: {len(root_children)})")
    check("fixture-item-found", item is not None,
          "the served subtree never exposed the Fluido item")
    if item is not None:
        item_name, item_path = item
        description = call(bus, item_name, item_path,
                            f"{ATSPI}.Accessible", "GetDescription",
                            None, "(s)").unpack()[0]
        check("fixture-item-description",
              description == "The accessible item under test", description)

        # The child index: the served index in its parent (the heading
        # precedes the item).
        index = call(bus, item_name, item_path, f"{ATSPI}.Accessible",
                     "GetIndexInParent", None, "(i)").unpack()[0]
        check("fixture-item-index", index == 1, f"index: {index}")

        item_interfaces = call(bus, item_name, item_path,
                               f"{ATSPI}.Accessible", "GetInterfaces",
                               None, "(as)").unpack()[0]
        check("fixture-item-interfaces",
              f"{ATSPI}.Component" in item_interfaces and
              f"{ATSPI}.Action" in item_interfaces,
              f"{item_interfaces}")

        # The bounds: window-relative extents are served for every
        # coordinate type (the Wayland limitation is the documented
        # behavior).
        extents = call(bus, item_name, item_path, f"{ATSPI}.Component",
                       "GetExtents", GLib.Variant("(u)", (0,)),
                       "((iiii))").unpack()[0]
        check("fixture-item-extents",
              extents[2] > 0 and extents[3] > 0, f"extents: {extents}")

        # --- The live event subscription: the item's tree changes. ----
        events = []
        bus.signal_subscribe(
            item_name, f"{ATSPI}.Event.Object", "ChildrenChanged",
            item_path, None, Gio.DBusSignalFlags.NONE,
            lambda c, s, p, i, m: events.append((i, m.unpack())))

        # --- The action invocation: DoAction on the item. --------------
        actions = call(bus, item_name, item_path, f"{ATSPI}.Action",
                       "GetActions", None, "(a(sss))").unpack()[0]
        check("fixture-item-has-actions", len(actions) > 0,
              f"{actions}")
        activated = False
        for which, (action_name, _, _) in enumerate(actions):
            if action_name == "activate":
                activated = call(bus, item_name, item_path,
                                 f"{ATSPI}.Action", "DoAction",
                                 GLib.Variant("(i)", (which,)),
                                 "(b)").unpack()[0]
                break
        check("fixture-item-activate", activated)

        # The focus request through Component.GrabFocus.
        focused = call(bus, item_name, item_path, f"{ATSPI}.Component",
                       "GrabFocus", None, "(b)").unpack()[0]
        check("fixture-item-grabfocus", focused)

        # Pump the bus so the action's tree mutation publishes and the
        # subscribed ChildrenChanged event of the served node arrives.
        main_loop = GLib.MainLoop()
        event_deadline = time.monotonic() + 8.0

        def arrived():
            if events or time.monotonic() > event_deadline:
                main_loop.quit()
                return False
            return True

        GLib.timeout_add(100, arrived)
        main_loop.run()
        check("fixture-item-live-event", len(events) > 0,
              "the subscribed ChildrenChanged event of the activated "
              "item never arrived")

    # --- The end signal: the provider observes the done file. -------------
    with open("/tmp/fluido-atspi-client-done", "w") as done:
        done.write("done\n")

    if FAILURES:
        print(f"atspi_client: {len(FAILURES)} failure(s): {FAILURES}")
        return 1
    print("atspi_client: all verifications passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
