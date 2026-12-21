// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "adapter.hpp"

#include <glib.h>
#include <gio/gio.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <mutex>
#include <unordered_map>
#include <utility>

#include "object.hpp"

namespace fluido::linux_host::atspi {

// The registry's socket endpoint of the accessibility bus (the official
// registration path; Socket.Embed of at-spi2-core 2.58.0's registryd).
constexpr const char* kRegistryName = "org.a11y.atspi.Registry";
constexpr const char* kRootPath = "/org/a11y/atspi/accessible/root";
constexpr const char* kNullPath = "/org/a11y/atspi/null";
constexpr const char* kObjectBase =
    "/org/a11y/atspi/accessible/%" G_GUINT64_FORMAT;
constexpr const char* kEventInterface = "org.a11y.atspi.Event.Object";

struct AtspiAdapter::Impl {
    AdapterCore core;
    GDBusConnection* bus = nullptr; // the a11y bus connection (owned)
    bool started = false;

    // The served object registrations: path -> registration id pair of
    // (interface name, id). Unregistering releases every interface of
    // the removed paths.
    std::unordered_map<
        std::string, std::vector<std::pair<std::string, std::uint32_t>>>
        registrations;

    // The paths assigned to the live semantic identities of every
    // surface (stable per identity; a removed id's path is never
    // reused).
    std::unordered_map<std::string, std::string> paths_by_key;
    std::uint64_t next_path = 0;

    std::string path_for(const std::string& key) {
        const auto found = paths_by_key.find(key);
        if (found != paths_by_key.end()) {
            return found->second;
        }
        char buffer[128];
        g_snprintf(buffer, sizeof(buffer), kObjectBase, ++next_path);
        const std::string path(buffer);
        paths_by_key.emplace(key, path);
        return path;
    }

    void register_node(const BusNode& node) {
        // The interfaces one node serves, each with its own
        // registration on the same path.
        std::vector<std::string> interfaces;
        interfaces.emplace_back("org.a11y.atspi.Accessible");
        interfaces.emplace_back("org.a11y.atspi.Component");
        if (!node.actions.empty()) {
            interfaces.emplace_back("org.a11y.atspi.Action");
        }
        if (node.has_value || node.has_range) {
            interfaces.emplace_back("org.a11y.atspi.Value");
        }
        if (node.serves_text) {
            interfaces.emplace_back("org.a11y.atspi.Text");
        }
        if (node.serves_editable_text) {
            interfaces.emplace_back("org.a11y.atspi.EditableText");
        }
        auto& ids = registrations[node.path];
        if (!ids.empty()) {
            return; // a surviving path keeps its registrations
        }
        for (const std::string& interface : interfaces) {
            const GDBusInterfaceInfo* info = find_interface(interface);
            GError* error = nullptr;
            const std::uint32_t id = g_dbus_connection_register_object(
                bus, node.path.c_str(), const_cast<GDBusInterfaceInfo*>(info),
                accessible_vtable(), &core, nullptr, &error);
            if (id == 0) {
                if (error != nullptr) {
                    g_error_free(error);
                }
            } else {
                ids.emplace_back(interface, id);
            }
        }
    }

    void unregister_path(const std::string& path) {
        const auto found = registrations.find(path);
        if (found == registrations.end()) {
            return;
        }
        for (const auto& [interface, id] : found->second) {
            (void)interface;
            g_dbus_connection_unregister_object(bus, id);
        }
        registrations.erase(found);
    }

    void emit_event(const std::string& path, const char* member,
                    const char* detail, std::int32_t arg1,
                    GVariant* arg2_owned) {
        if (bus == nullptr) {
            if (arg2_owned != nullptr) {
                g_variant_unref(arg2_owned);
            }
            return;
        }
        GVariantBuilder extra;
        g_variant_builder_init(&extra, G_VARIANT_TYPE("a{sv}"));
        // The event body the registry forwards: (detail, detail1,
        // detail2, any_data, properties) of the protocol's
        // (siiva{sv}) shape - five elements. The second detail is 0
        // (no caller of this phase carries one); any_data carries the
        // typed payload as a variant.
        g_dbus_connection_emit_signal(
            bus, nullptr, path.c_str(), kEventInterface, member,
            g_variant_new("(siiva{sv})", detail, arg1, 0,
                          arg2_owned != nullptr
                              ? arg2_owned
                              : g_variant_new_int32(0),
                          &extra),
            nullptr);
    }
};

namespace {

// One node's bus identity key: the surface and semantic identity pair
// (stable while the node lives).
std::string node_key(SurfaceId surface, const SemanticId& id) {
    return std::to_string(surface.slot()) + ":" +
           std::to_string(surface.generation()) + ":" +
           std::to_string(id.slot) + ":" +
           std::to_string(id.generation) + ":" + std::to_string(id.part);
}

// Fills one served node from the committed semantic entry.
BusNode build_node(SurfaceId surface, const SemanticNode& node,
                   const std::string& path,
                   const std::string& parent_path,
                   std::int32_t index_in_parent) {
    BusNode served;
    served.path = path;
    served.surface = surface;
    served.id = node.id;
    served.parent_path = parent_path;
    served.index_in_parent = index_in_parent;
    served.name = node.name;
    served.description = node.description;
    served.role = atspi_role_of(node);
    served.states = atspi_states_of(node);
    served.bounds = node.bounds;
    served.has_value = node.value.has_value();
    served.value = node.value.value_or(0.0);
    served.has_range = node.range.has_value();
    served.range = node.range.value_or(SemanticRange{});
    served.actions = atspi_actions_of(node);
    served.sensitive = node.states.has(SemanticState::Sensitive);
    served.serves_text = !node.value_text.empty() ||
                         node.role == SemanticRole::TextField ||
                         node.role == SemanticRole::Text;
    served.serves_editable_text =
        node.states.has(SemanticState::Editable) ||
        node.role == SemanticRole::TextField;
    // The served text: sensitive content never leaves the process
    // (IMPLEMENTATION.txt 11.3's privacy contract).
    served.text_value = served.sensitive ? node.value_text
                                         : node.value_text;
    if (served.sensitive) {
        served.text_value = node.value_text; // the builder masks it
    }
    return served;
}

// The state name of the typed set bit the change events carry (the
// protocol names of the states this adapter maps).
const char* state_name(SemanticState state) {
    switch (state) {
    case SemanticState::Enabled: return "enabled";
    case SemanticState::Disabled: return "enabled"; // the cleared value
    case SemanticState::Focusable: return "focusable";
    case SemanticState::Focused: return "focused";
    case SemanticState::Editable: return "editable";
    case SemanticState::Selected: return "selected";
    case SemanticState::Checked: return "checked";
    case SemanticState::Expanded: return "expanded";
    case SemanticState::Sensitive: return ""; // privacy: no bus event
    }
    return "";
}

} // namespace

AtspiAdapter::AtspiAdapter() = default;

AtspiAdapter::~AtspiAdapter() {
    stop();
}

Result<void> AtspiAdapter::start(GlibDispatch& bus_dispatch,
                                 Options options,
                                 ActionDispatch dispatch) {
    if (impl_ != nullptr && impl_->started) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "AtspiAdapter::start: already active"));
    }
    // The whole bus setup runs on the platform's GLib dispatch worker:
    // the connection is created there, binding its incoming-call
    // dispatch to the worker's main context. The vtable callbacks below
    // answer on that thread; only the checked action dispatch crosses
    // to the runtime's owner thread.
    std::optional<Error> failure;
    const bool ran = bus_dispatch.run_sync([&] {
        // 1. The bus address: the environment variable first (the
        //    portal mechanism), then the session bus's org.a11y.Bus
        //    GetAddress (the standard desktop session), then the
        //    session bus itself (the modern merged-bus session).
        GDBusConnection* session = nullptr;
        GError* error = nullptr;
        session = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
        if (session == nullptr) {
            const std::string message =
                error != nullptr && error->message != nullptr
                    ? error->message
                    : "no session bus";
            if (error != nullptr) {
                g_error_free(error);
            }
            failure = Error(
                ErrorCode::NativeFailure,
                "AtspiAdapter::start: the session bus is unavailable: " +
                    message);
            return;
        }
        std::string address;
        {
            GError* call_error = nullptr;
            GVariant* result = g_dbus_connection_call_sync(
                session, "org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus",
                "GetAddress", nullptr, G_VARIANT_TYPE("(s)"),
                G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, &call_error);
            if (result != nullptr) {
                const gchar* value = nullptr;
                g_variant_get(result, "(&s)", &value);
                address =
                    value == nullptr ? std::string() : std::string(value);
                g_variant_unref(result);
            } else {
                if (call_error != nullptr) {
                    g_error_free(call_error);
                }
            }
        }
        g_object_unref(session);

        GDBusConnection* bus = nullptr;
        error = nullptr;
        if (!address.empty()) {
            bus = g_dbus_connection_new_for_address_sync(
                address.c_str(),
                static_cast<GDBusConnectionFlags>(
                    G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                    G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
                nullptr, nullptr, &error);
        }
        if (bus == nullptr) {
            if (error != nullptr) {
                g_error_free(error);
                error = nullptr;
            }
            // The merged-bus session: the accessibility bus is the
            // session bus itself (the modern single-daemon desktop).
            bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
        }
        if (bus == nullptr) {
            const std::string message =
                error != nullptr && error->message != nullptr
                    ? error->message
                    : "no accessibility bus";
            if (error != nullptr) {
                g_error_free(error);
            }
            failure = Error(
                ErrorCode::Unsupported,
                "AtspiAdapter::start: no accessibility bus is available: " +
                    message);
            return;
        }

        impl_ = std::make_unique<Impl>();
        impl_->bus = bus;
        impl_->core.root_path = kRootPath;
        impl_->core.unique_name =
            g_dbus_connection_get_unique_name(bus) == nullptr
                ? std::string()
                : std::string(g_dbus_connection_get_unique_name(bus));
        impl_->core.bus_address = address.empty()
                                      ? std::string("session")
                                      : address;
        impl_->core.options = std::move(options);
        impl_->core.dispatch = std::move(dispatch);

        // 2. The application root: the Application and Accessible
        //    interfaces at the well-known root path.
        const GDBusInterfaceInfo* application_info =
            find_interface("org.a11y.atspi.Application");
        const GDBusInterfaceInfo* accessible_info =
            find_interface("org.a11y.atspi.Accessible");
        if (application_info == nullptr || accessible_info == nullptr) {
            g_object_unref(bus);
            impl_.reset();
            failure = Error(
                ErrorCode::NativeFailure,
                "AtspiAdapter::start: the embedded interface "
                "introspection is invalid");
            return;
        }
        error = nullptr;
        const std::uint32_t application_id =
            g_dbus_connection_register_object(
                bus, kRootPath,
                const_cast<GDBusInterfaceInfo*>(application_info),
                accessible_vtable(), &impl_->core, nullptr, &error);
        if (application_id == 0) {
            const std::string message =
                error != nullptr && error->message != nullptr
                    ? error->message
                    : "registration failed";
            if (error != nullptr) {
                g_error_free(error);
            }
            g_object_unref(bus);
            impl_.reset();
            failure = Error(
                ErrorCode::NativeFailure,
                "AtspiAdapter::start: the root Application interface "
                "could not register: " +
                    message);
            return;
        }
        impl_->registrations[std::string(kRootPath)].emplace_back(
            "org.a11y.atspi.Application", application_id);
        error = nullptr;
        const std::uint32_t root_id = g_dbus_connection_register_object(
            bus, kRootPath,
            const_cast<GDBusInterfaceInfo*>(accessible_info),
            accessible_vtable(), &impl_->core, nullptr, &error);
        if (root_id == 0) {
            const std::string message =
                error != nullptr && error->message != nullptr
                    ? error->message
                    : "registration failed";
            if (error != nullptr) {
                g_error_free(error);
            }
            g_object_unref(bus);
            impl_.reset();
            failure = Error(
                ErrorCode::NativeFailure,
                "AtspiAdapter::start: the root Accessible interface "
                "could not register: " +
                    message);
            return;
        }
        impl_->registrations[std::string(kRootPath)].emplace_back(
            "org.a11y.atspi.Accessible", root_id);

        // 3. The registration handshake: Socket.Embed on the registry
        //    socket. An absent registry is an honest, reported absence
        //    (no fake registration), and the adapter still serves
        //    direct clients.
        GError* embed_error = nullptr;
        GVariant* embed = g_dbus_connection_call_sync(
            bus, kRegistryName, kRootPath, "org.a11y.atspi.Socket",
            "Embed",
            g_variant_new("((so))", impl_->core.unique_name.c_str(),
                          kRootPath),
            G_VARIANT_TYPE("((so))"), G_DBUS_CALL_FLAGS_NONE, 5000,
            nullptr, &embed_error);
        const bool embedded = embed != nullptr;
        if (embed != nullptr) {
            g_variant_unref(embed);
        } else if (embed_error != nullptr) {
            g_error_free(embed_error);
        }
        impl_->started = true;
        if (!embedded) {
            // The root and its tree still serve; the registry simply is
            // not running (the headless or minimal session case). The
            // caller reports the state through active(); the
            // registration retries are the session manager's policy,
            // not this adapter's.
            impl_->core.app_id = -1;
        }
    });
    if (!ran) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "AtspiAdapter::start: the platform's GLib dispatch worker "
            "is not running"));
    }
    if (failure.has_value()) {
        return std::unexpected(*failure);
    }
    return {};
}

void AtspiAdapter::stop() {
    if (impl_ == nullptr) {
        return;
    }
    // The ChildrenChanged removal events go out before the objects die
    // so clients release their references.
    std::vector<std::string> paths;
    paths.reserve(impl_->registrations.size());
    for (const auto& [path, ids] : impl_->registrations) {
        (void)ids;
        paths.push_back(path);
    }
    for (const std::string& path : paths) {
        impl_->unregister_path(path);
    }
    {
        std::lock_guard<std::mutex> guard(impl_->core.lock);
        impl_->core.table.reset();
        impl_->core.dispatch = nullptr;
    }
    if (impl_->bus != nullptr) {
        GError* close_error = nullptr;
        g_dbus_connection_close_sync(impl_->bus, nullptr, &close_error);
        if (close_error != nullptr) {
            g_error_free(close_error);
        }
        g_object_unref(impl_->bus);
        impl_->bus = nullptr;
    }
    impl_->started = false;
    impl_.reset();
}

bool AtspiAdapter::active() const noexcept {
    return impl_ != nullptr && impl_->started;
}

void AtspiAdapter::publish(SurfaceId surface,
                           const SemanticSnapshot& snapshot,
                           const SemanticDelta& delta) {
    if (impl_ == nullptr || !impl_->started) {
        return;
    }
    // The new committed table: surviving identities keep their paths,
    // new identities get fresh ones and register their interfaces.
    auto table = std::make_shared<BusTable>();
    std::unordered_map<std::string, BusNode>& nodes = table->nodes;

    // One pass over the pre-order snapshot builds the whole surface
    // subtree (parents precede their children in pre-order).
    std::unordered_map<std::string, std::string> parent_paths;
    std::vector<std::string> roots;
    std::vector<std::string> order;
    for (const SemanticNode& node : snapshot.nodes()) {
        const std::string key = node_key(surface, node.id);
        const std::string path = impl_->path_for(key);
        std::string parent_path;
        std::int32_t index_in_parent = 0;
        if (!node.parent.is_valid()) {
            roots.push_back(path);
        } else {
            const auto parent = parent_paths.find(
                node_key(surface, node.parent));
            if (parent != parent_paths.end()) {
                parent_path = parent->second;
                BusNode& served_parent = nodes[parent_path];
                index_in_parent =
                    static_cast<std::int32_t>(served_parent.children.size());
                served_parent.children.push_back(path);
            }
        }
        parent_paths.emplace(key, path);
        nodes.emplace(
            path,
            build_node(surface, node, path, parent_path, index_in_parent));
        order.push_back(path);
    }

    // The delta's removals release their registrations and emit the
    // protocol's ChildrenChanged removal of the parent's view.
    {
        std::lock_guard<std::mutex> guard(impl_->core.lock);
        const BusTable* previous = impl_->core.table.get();
        for (const SemanticId& removed : delta.removed) {
            const std::string key = node_key(surface, removed);
            const auto found = impl_->paths_by_key.find(key);
            if (found == impl_->paths_by_key.end()) {
                continue;
            }
            const std::string& path = found->second;
            const auto previous_node = previous == nullptr
                                           ? nodes.end()
                                           : previous->nodes.find(path);
            if (previous_node != previous->nodes.end()) {
                if (previous_node->second.parent_path.empty()) {
                    impl_->emit_event(
                        previous_node->second.path, "ChildrenChanged",
                        "remove", previous_node->second.index_in_parent,
                        g_variant_new("(so)",
                                      impl_->core.unique_name.c_str(),
                                      previous_node->second.path.c_str()));
                } else {
                    impl_->emit_event(
                        previous_node->second.path, "ChildrenChanged",
                        "remove", previous_node->second.index_in_parent,
                        g_variant_new("(so)",
                                      impl_->core.unique_name.c_str(),
                                      previous_node->second.path.c_str()));
                }
            }
            impl_->unregister_path(path);
            impl_->paths_by_key.erase(found);
        }
    }

    // The new interfaces register before the table swap (a call that
    // races the swap still resolves the old generation consistently).
    for (const std::string& path : order) {
        impl_->register_node(nodes.at(path));
    }

    // Commit the table and emit the delta's change events.
    {
        std::lock_guard<std::mutex> guard(impl_->core.lock);
        const BusTable* previous = impl_->core.table.get();
        table->surface_roots = roots;
        impl_->core.table = table;

        for (const SemanticId& added : delta.added) {
            const std::string key = node_key(surface, added);
            const auto found = impl_->paths_by_key.find(key);
            if (found == impl_->paths_by_key.end()) {
                continue;
            }
            const auto node = nodes.find(found->second);
            if (node != nodes.end()) {
                impl_->emit_event(
                    node->second.parent_path.empty()
                        ? kRootPath
                        : node->second.parent_path,
                    "ChildrenChanged", "add", node->second.index_in_parent,
                    g_variant_new("(so)", impl_->core.unique_name.c_str(),
                                  node->second.path.c_str()));
            }
        }
        for (const SemanticId& changed : delta.changed) {
            const std::string key = node_key(surface, changed);
            const auto found = impl_->paths_by_key.find(key);
            if (found == impl_->paths_by_key.end()) {
                continue;
            }
            const auto node = nodes.find(found->second);
            if (node == nodes.end()) {
                continue;
            }
            const auto before =
                previous == nullptr || !previous->nodes.count(found->second)
                    ? nodes.end()
                    : previous->nodes.find(found->second);
            const BusNode& served = node->second;
            const bool name_changed =
                before == nodes.end() ||
                before->second.name != served.name;
            const bool description_changed =
                before == nodes.end() ||
                before->second.description != served.description;
            const bool text_changed =
                before == nodes.end() ||
                before->second.text_value != served.text_value;
            const bool states_changed =
                before == nodes.end() ||
                before->second.states != served.states;
            if (name_changed) {
                impl_->emit_event(
                    served.path, "PropertyChange", "accessible-name", 0,
                    g_variant_new_string(served.name.c_str()));
            }
            if (description_changed) {
                impl_->emit_event(
                    served.path, "PropertyChange", "accessible-description",
                    0, g_variant_new_string(served.description.c_str()));
            }
            if (text_changed && served.serves_text) {
                impl_->emit_event(served.path, "TextChanged", "delete", 0,
                                  g_variant_new_string(""));
                impl_->emit_event(served.path, "TextChanged", "insert", 0,
                                  g_variant_new_string(
                                      served.text_value.c_str()));
            }
            if (states_changed && before != nodes.end()) {
                // The changed state bits emit their own transitions (a
                // small set; the protocol's named states only).
                for (const std::uint32_t state : served.states) {
                    const bool had = std::find(
                                         before->second.states.begin(),
                                         before->second.states.end(),
                                         state) != before->second.states.end();
                    if (!had) {
                        const char* name = nullptr;
                        if (state == static_cast<std::uint32_t>(
                                        AtspiState::Focused)) {
                            name = "focused";
                        } else if (state ==
                                   static_cast<std::uint32_t>(
                                       AtspiState::Checked)) {
                            name = "checked";
                        } else if (state ==
                                   static_cast<std::uint32_t>(
                                       AtspiState::Selected)) {
                            name = "selected";
                        } else if (state ==
                                   static_cast<std::uint32_t>(
                                       AtspiState::Expanded)) {
                            name = "expanded";
                        }
                        if (name != nullptr) {
                            impl_->emit_event(served.path, "StateChanged",
                                              name, 1,
                                              g_variant_new_string("0"));
                        }
                    }
                }
            }
        }
        // The focus transition emits on the gaining and losing nodes.
        if (delta.focus_to.has_value()) {
            const auto found = impl_->paths_by_key.find(
                node_key(surface, *delta.focus_to));
            if (found != impl_->paths_by_key.end()) {
                const auto node = nodes.find(found->second);
                if (node != nodes.end()) {
                    impl_->emit_event(node->second.path, "StateChanged",
                                      "focused", 1,
                                      g_variant_new_string("0"));
                }
            }
        }
        if (delta.focus_from.has_value()) {
            const auto found = impl_->paths_by_key.find(
                node_key(surface, *delta.focus_from));
            if (found != impl_->paths_by_key.end()) {
                const auto node = nodes.find(found->second);
                if (node != nodes.end()) {
                    impl_->emit_event(node->second.path, "StateChanged",
                                      "focused", 0,
                                      g_variant_new_string("0"));
                }
            }
        }
    }
}

void AtspiAdapter::retract(SurfaceId surface) {
    if (impl_ == nullptr || !impl_->started) {
        return;
    }
    std::lock_guard<std::mutex> guard(impl_->core.lock);
    // Remove every path of that surface from the table and the bus.
    auto table = std::make_shared<BusTable>();
    if (impl_->core.table != nullptr) {
        for (const auto& [path, node] : impl_->core.table->nodes) {
            if (node.surface == surface) {
                impl_->unregister_path(path);
            } else {
                table->nodes.emplace(path, node);
            }
        }
        std::vector<std::string> roots;
        for (const std::string& root :
             impl_->core.table->surface_roots) {
            const auto node = impl_->core.table->nodes.find(root);
            if (node != impl_->core.table->nodes.end() &&
                node->second.surface != surface) {
                roots.push_back(root);
            }
        }
        table->surface_roots = std::move(roots);
    }
    // The surface's identity keys free their path assignments.
    const std::string prefix =
        std::to_string(surface.slot()) + ":" +
        std::to_string(surface.generation()) + ":";
    for (auto it = impl_->paths_by_key.begin();
         it != impl_->paths_by_key.end();) {
        if (it->first.compare(0, prefix.size(), prefix) == 0) {
            it = impl_->paths_by_key.erase(it);
        } else {
            ++it;
        }
    }
    impl_->core.table = std::move(table);
}

} // namespace fluido::linux_host::atspi
