// AT-SPI adapter (Linux): exposes the Fluido accessibility tree on the
// accessibility D-Bus bus the way GTK and Qt applications do.
//
// The protocol: watch for the accessibility bus (org.a11y.Bus on the
// session bus), ask it for the bus address, register the application, and
// serve org.a11y.atspi.Accessible/Component/Action/Value/Text/EditableText
// on every node object. The registry embeds the root through its Socket
// interface. Everything runs on the host thread: GDBus dispatches in
// whichever thread iterates the main context, which is the host.

#include "accessibility/access_adapter.hpp"

#include <fluido/context.hpp>

#include <gio/gio.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fluido {

#if defined(__linux__)

namespace {

// Roles as AT-SPI knows them: the names from GetRoleName and the numbers
// from GetRole, both from the at-spi2-core enumeration.
const char* atspi_role_name(const AccessNode& node) {
    // Layer groups and the root carry their own kind.
    switch (node.group) {
        case AccessGroup::Window: return "frame";
        case AccessGroup::Dialog: return "dialog";
        case AccessGroup::Alert: return "alert";
        case AccessGroup::Tooltip: return "tool tip";
        case AccessGroup::Group: break;
    }
    if (node.id == root_id()) {
        return "frame";
    }
    switch (node.role) {
        case Role::Button: return "push button";
        case Role::Link: return "link";
        case Role::CheckBox: return "check box";
        case Role::Switch: return "toggle button";
        case Role::RadioButton: return "radio button";
        case Role::Slider: return "slider";
        case Role::SpinButton: return "spin button";
        case Role::TextInput: return "entry";
        case Role::MultilineTextInput: return "text";
        case Role::PasswordInput: return "password text";
        case Role::SearchInput: return "entry";
        case Role::Label: return "label";
        case Role::Heading: return "heading";
        case Role::Tab: return "page tab";
        case Role::TabList: return "page tab list";
        case Role::MenuItem: return "menu item";
        case Role::ComboBox: return "combo box";
        case Role::ProgressIndicator: return "progress bar";
        case Role::Meter: return "level bar";
        case Role::Image: return "image";
        case Role::ColorWell: return "color chooser";
        case Role::ScrollView: return "scroll pane";
        case Role::List: return "list";
        case Role::ListItem: return "list item";
        case Role::Group: return "panel";
    }
    return "panel";
}

guint32 atspi_role_number(const AccessNode& node) {
    switch (node.group) {
        case AccessGroup::Window: return 73;  // FRAME
        case AccessGroup::Dialog: return 46;  // DIALOG
        case AccessGroup::Alert: return 35;   // ALERT
        case AccessGroup::Tooltip: return 92;  // TOOLTIP
        case AccessGroup::Group: break;
    }
    if (node.id == root_id()) {
        return 73;  // FRAME
    }
    switch (node.role) {
        case Role::Button: return 61;    // PUSH_BUTTON
        case Role::Link: return 90;     // LINK
        case Role::CheckBox: return 44;  // CHECK_BOX
        case Role::Switch: return 76;   // TOGGLE_BUTTON
        case Role::RadioButton: return 50;  // RADIO_BUTTON
        case Role::Slider: return 65;   // SLIDER
        case Role::SpinButton: return 41;  // SPIN_BUTTON
        case Role::TextInput: return 42;  // ENTRY
        case Role::MultilineTextInput: return 89;  // TEXT
        case Role::PasswordInput: return 102;  // PASSWORD_TEXT
        case Role::SearchInput: return 42;  // ENTRY
        case Role::Label: return 29;    // LABEL
        case Role::Heading: return 137;  // HEADING
        case Role::Tab: return 67;     // PAGE_TAB
        case Role::TabList: return 68;  // PAGE_TAB_LIST
        case Role::MenuItem: return 36;  // MENU_ITEM
        case Role::ComboBox: return 45;  // COMBO_BOX
        case Role::ProgressIndicator: return 54;  // PROGRESS_BAR
        case Role::Meter: return 91;   // LEVEL_BAR
        case Role::Image: return 22;   // IMAGE
        case Role::ColorWell: return 39;  // COLOR_CHOOSER
        case Role::ScrollView: return 63;  // SCROLL_PANE
        case Role::List: return 33;    // LIST
        case Role::ListItem: return 34;  // LIST_ITEM
        case Role::Group: return 88;   // PANEL
    }
    return 88;
}

// States of the AT-SPI StateSet bitfield.
enum AtspiState : std::uint64_t {
    ATSPI_STATE_ACTIVE = 1ULL << 5,
    ATSPI_STATE_FOCUSABLE = 1ULL << 11,
    ATSPI_STATE_FOCUSED = 1ULL << 12,
    ATSPI_STATE_VISIBLE = 1ULL << 59,
    ATSPI_STATE_SHOWING = 1ULL << 47,
    ATSPI_STATE_CHECKED = 1ULL << 16,
    ATSPI_STATE_ENABLED = 1ULL << 36,
    ATSPI_STATE_SENSITIVE = 1ULL << 42,
    ATSPI_STATE_SELECTED = 1ULL << 41,
    ATSPI_STATE_EXPANDED = 1ULL << 38,
    ATSPI_STATE_EXPANDABLE = 1ULL << 37,
    ATSPI_STATE_EDITABLE = 1ULL << 28,
    ATSPI_STATE_SINGLE_LINE = 1ULL << 44,
};

struct NodeObject {
    /// Path on the accessibility bus: /org/fluido/root for the root,
    /// /org/fluido/N for every other node.
    std::string path;
    /// Index into the current tree snapshot.
    int index = -1;
    /// Registration ids, one per registered interface.
    std::vector<guint> registrations;
};

const char* const k_interfaces_xml =
    "<node>"
    "<interface name='org.a11y.atspi.Accessible'>"
    "<method name='GetRoleName'><arg direction='out' type='s'/></method>"
    "<method name='GetLocalizedName'><arg direction='out' type='s'/></method>"
    "<method name='GetRole'><arg direction='out' type='u'/></method>"
    "<method name='GetState'><arg direction='out' type='(uu)'/></method>"
    "<method name='GetAttributes'><arg direction='out' type='a{ss}'/></method>"
    "<method name='GetApplication'><arg direction='out' type='o'/></method>"
    "<method name='GetChildCount'><arg direction='out' type='i'/></method>"
    "<method name='GetChildAtIndex'><arg direction='in' type='i'/>"
    "<arg direction='out' type='o'/></method>"
    "<method name='GetChildren'><arg direction='out' type='ao'/></method>"
    "<method name='GetIndexInParent'><arg direction='out' type='i'/></method>"
    "<method name='GetParent'><arg direction='out' type='(so)'/></method>"
    "<method name='GetInterfaces'><arg direction='out' type='as'/></method>"
    "<method name='GetName'><arg direction='out' type='s'/></method>"
    "<method name='GetDescription'><arg direction='out' type='s'/></method>"
    "</interface>"
    "<interface name='org.a11y.atspi.Component'>"
    "<method name='Contains'><arg direction='in' type='i'/><arg direction='in' type='i'/>"
    "<arg direction='in' type='u'/><arg direction='out' type='b'/></method>"
    "<method name='GetAccessibleAtPoint'><arg direction='in' type='i'/>"
    "<arg direction='in' type='i'/><arg direction='in' type='u'/>"
    "<arg direction='out' type='o'/></method>"
    "<method name='GetExtents'><arg direction='in' type='u'/>"
    "<arg direction='out' type='(iiii)'/></method>"
    "<method name='GetPosition'><arg direction='in' type='u'/>"
    "<arg direction='out' type='(ii)'/></method>"
    "<method name='GetSize'><arg direction='in' type='u'/>"
    "<arg direction='out' type='(ii)'/></method>"
    "<method name='GrabFocus'><arg direction='out' type='b'/></method>"
    "</interface>"
    "<interface name='org.a11y.atspi.Action'>"
    "<method name='GetDescription'><arg direction='in' type='i'/>"
    "<arg direction='out' type='s'/></method>"
    "<method name='GetName'><arg direction='in' type='i'/>"
    "<arg direction='out' type='s'/></method>"
    "<method name='GetKeyBinding'><arg direction='in' type='i'/>"
    "<arg direction='out' type='s'/></method>"
    "<method name='GetActions'><arg direction='out' type='a(sss)'/></method>"
    "<method name='DoAction'><arg direction='in' type='i'/>"
    "<arg direction='out' type='b'/></method>"
    "</interface>"
    "<interface name='org.a11y.atspi.Value'>"
    "<property name='CurrentValue' type='d' access='readwrite'/>"
    "<property name='MinimumValue' type='d' access='read'/>"
    "<property name='MaximumValue' type='d' access='read'/>"
    "<property name='MinimumIncrement' type='d' access='read'/>"
    "</interface>"
    "<interface name='org.a11y.atspi.Text'>"
    "<method name='GetCharacterCount'><arg direction='out' type='i'/></method>"
    "<method name='GetText'><arg direction='in' type='i'/>"
    "<arg direction='in' type='i'/><arg direction='out' type='s'/></method>"
    "<method name='GetCaretOffset'><arg direction='out' type='i'/></method>"
    "</interface>"
    "<interface name='org.a11y.atspi.EditableText'>"
    "<method name='SetTextContents'><arg direction='in' type='s'/>"
    "<arg direction='out' type='b'/></method>"
    "</interface>"
    "<interface name='org.a11y.atspi.Socket'>"
    "<method name='Embed'><arg direction='in' type='o'/></method>"
    "</interface>"
    "</node>";

class AtspiAdapter final : public AccessAdapter {
  public:
    AtspiAdapter() = default;
    ~AtspiAdapter() override { disconnect(); }

    bool poll(std::vector<Event>& events) override {
        ensure_session_watch();
        // Dispatch incoming method calls on the host thread.
        while (g_main_context_iteration(nullptr, FALSE)) {
        }
        for (const auto& [id, action] : requests_) {
            events.push_back(Event::access(id, action));
        }
        requests_.clear();
        return a11y_bus_ != nullptr;
    }

    void update(const AccessTree& tree) override {
        if (!a11y_bus_) {
            return;
        }
        last_tree_ = tree;
        rebuild_objects();
        emit_tree_signals();
    }

  private:
    // ----- session bus discovery of the accessibility bus -----

    static void on_name_appeared(
        GDBusConnection*, const gchar* name, const gchar* owner, gpointer user_data) {
        (void)owner;
        (void)name;
        static_cast<AtspiAdapter*>(user_data)->connect_to_a11y_bus();
    }

    static void on_name_vanished(GDBusConnection*, const gchar* name, gpointer user_data) {
        (void)name;
        static_cast<AtspiAdapter*>(user_data)->disconnect();
    }

    void ensure_session_watch() {
        if (session_watch_id_ != 0 || session_failed_) {
            return;
        }
        GError* error = nullptr;
        GDBusConnection* session = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
        if (!session) {
            g_error_free(error);
            // No session bus: no screen reader can be listening.
            session_failed_ = true;
            return;
        }
        session_ = session;
        session_watch_id_ = g_bus_watch_name_on_connection(
            session_, "org.a11y.Bus", G_BUS_NAME_WATCHER_FLAGS_NONE, on_name_appeared,
            on_name_vanished, this, nullptr);
    }

    void connect_to_a11y_bus() {
        if (a11y_bus_) {
            return;
        }
        GError* error = nullptr;
        GVariant* address = g_dbus_connection_call_sync(
            session_, "org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus", "GetAddress",
            nullptr, G_VARIANT_TYPE("(s)"), G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &error);
        if (!address) {
            g_error_free(error);
            return;
        }
        const gchar* addr = nullptr;
        g_variant_get(address, "(&s)", &addr);
        const std::string a11y_address = addr;
        g_variant_unref(address);

        a11y_bus_ = g_dbus_connection_new_for_address_sync(
            a11y_address.c_str(),
            static_cast<GDBusConnectionFlags>(
                G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT
                | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
            nullptr, nullptr, &error);
        if (!a11y_bus_) {
            g_error_free(error);
            return;
        }
        register_app();
    }

    void register_app() {
        GError* error = nullptr;
        g_dbus_connection_call_sync(
            a11y_bus_, "org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus", "RegisterApp",
            g_variant_new("(o)", app_path()), nullptr,
            G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &error);
        if (error) {
            g_error_free(error);
        }
    }

    void disconnect() {
        for (auto& [id, object] : objects_) {
            (void)id;
            unregister_object(object);
        }
        objects_.clear();
        if (a11y_bus_) {
            g_object_unref(a11y_bus_);
            a11y_bus_ = nullptr;
        }
        if (session_watch_id_ != 0) {
            g_bus_unwatch_name(session_watch_id_);
            session_watch_id_ = 0;
        }
        if (session_) {
            g_object_unref(session_);
            session_ = nullptr;
        }
        last_tree_.reset();
        session_failed_ = false;
    }

    // ----- object registration -----

    static const char* app_path() { return "/org/fluido"; }
    static const char* root_path() { return "/org/fluido/root"; }

    void unregister_object(NodeObject& object) {
        for (guint id : object.registrations) {
            g_dbus_connection_unregister_object(a11y_bus_, id);
        }
        object.registrations.clear();
    }

    const AccessNode* node_of(const NodeObject& object) const {
        if (!last_tree_ || object.index < 0
            || static_cast<std::size_t>(object.index) >= last_tree_->nodes.size()) {
            return nullptr;
        }
        return &last_tree_->nodes[static_cast<std::size_t>(object.index)];
    }

    const NodeObject* object_of_id(const Id& id) const {
        const auto it = objects_.find(id.value);
        return it == objects_.end() ? nullptr : &it->second;
    }

    // The GDBus vtable callback. The object is found by its path.
    static void on_method_call(
        GDBusConnection*, const gchar*, const gchar* object_path, const gchar*,
        const gchar* method_name, GVariant* parameters, GDBusMethodInvocation* invocation,
        gpointer user_data) {
        AtspiAdapter* self = static_cast<AtspiAdapter*>(user_data);
        const auto it = self->objects_by_path_.find(object_path);
        if (it == self->objects_by_path_.end()) {
            g_dbus_method_invocation_return_error(
                invocation, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_OBJECT, "unknown object");
            return;
        }
        NodeObject& object = self->objects_[it->second];
        self->handle_method(object, method_name, parameters, invocation);
    }

    static const GDBusInterfaceVTable k_vtable;

    void register_interfaces(NodeObject& object) {
        static GDBusNodeInfo* info = g_dbus_node_info_new_for_xml(k_interfaces_xml, nullptr);
        if (!info || !a11y_bus_) {
            return;
        }
        const AccessNode* node = node_of(object);
        const bool is_root = object.path == root_path();

        const auto add = [&](const char* name) {
            GDBusInterfaceInfo* iface = g_dbus_node_info_lookup_interface(info, name);
            if (!iface) {
                return;
            }
            const guint id = g_dbus_connection_register_object(
                a11y_bus_, object.path.c_str(), iface, &k_vtable, this, nullptr, nullptr);
            if (id != 0) {
                object.registrations.push_back(id);
            }
        };

        add("org.a11y.atspi.Accessible");
        add("org.a11y.atspi.Component");
        // The root offers the Socket the registry embeds us through.
        if (is_root) {
            add("org.a11y.atspi.Socket");
        }
        if (node) {
            if (node->action_click || node->action_focus || node->action_increment
                || node->action_set_value || node->action_replace_selection) {
                add("org.a11y.atspi.Action");
            }
            if (node->numeric) {
                add("org.a11y.atspi.Value");
            }
            if (role_text_input(node->role)) {
                add("org.a11y.atspi.Text");
                add("org.a11y.atspi.EditableText");
            } else if (node->role == Role::Label && !node->value.empty()) {
                // Static text is read through the Text interface.
                add("org.a11y.atspi.Text");
            }
        }
    }

    // ----- rebuilding the exposed tree -----

    void rebuild_objects() {
        const AccessTree& tree = *last_tree_;
        if (tree.nodes.empty()) {
            return;
        }
        // The last node of the tree is its root; it is served at the root
        // path. Every other node at /org/fluido/N.
        std::unordered_map<std::uint64_t, NodeObject> next;
        std::vector<std::uint64_t> fresh;
        for (std::size_t i = 0; i < tree.nodes.size(); ++i) {
            const AccessNode& node = tree.nodes[i];
            const bool is_root = node.id == root_id();
            std::string path;
            if (is_root) {
                path = root_path();
            } else {
                path = "/org/fluido/" + std::to_string(next_path_counter_++);
            }
            const auto existing = objects_.find(node.id.value);
            if (existing != objects_.end() && existing->second.index >= 0) {
                NodeObject object = existing->second;
                object.index = static_cast<int>(i);
                next.emplace(node.id.value, std::move(object));
            } else {
                fresh.push_back(node.id.value);
                next.emplace(node.id.value, NodeObject{path, static_cast<int>(i), {}});
            }
        }
        // Objects that are gone are unregistered, the rest replaced.
        for (auto& [id, object] : objects_) {
            if (!next.count(id)) {
                unregister_object(object);
            }
        }
        objects_ = std::move(next);
        rebuild_path_index();
        for (const std::uint64_t id : fresh) {
            register_interfaces(objects_.at(id));
        }
    }

    void rebuild_path_index() {
        objects_by_path_.clear();
        for (const auto& [id, object] : objects_) {
            objects_by_path_[object.path] = id;
        }
    }

    void emit_tree_signals() {
        // Children changed on the root: the signal screen readers rescan
        // the tree for. Details follow the AT-SPI convention.
        if (!a11y_bus_ || !last_tree_ || last_tree_->nodes.empty()) {
            return;
        }
        GVariantBuilder details;
        g_variant_builder_init(&details, G_VARIANT_TYPE("a{ss}"));
        g_dbus_connection_emit_signal(
            a11y_bus_, nullptr, root_path(), "org.a11y.atspi.Event.Object", "ChildrenChanged",
            g_variant_new("(ii(o)a{ss})", 0, 0, root_path(), &details), nullptr);
        // Announce the focus, so the reader lands somewhere useful.
        const Id focus = last_tree_->focus;
        if (focus != root_id()) {
            if (const NodeObject* object = object_of_id(focus)) {
                g_variant_builder_init(&details, G_VARIANT_TYPE("a{ss}"));
                g_dbus_connection_emit_signal(
                    a11y_bus_, nullptr, object->path.c_str(), "org.a11y.atspi.Event.Object",
                    "Focus", g_variant_new("(ii(o)a{ss})", 0, 0, object->path.c_str(), &details),
                    nullptr);
            }
        }
    }

    // ----- answering method calls -----

    void handle_method(
        NodeObject& object, const std::string& method_name, GVariant* parameters,
        GDBusMethodInvocation* invocation) {
        const AccessNode* node = node_of(object);
        if (!node) {
            g_dbus_method_invocation_return_value(invocation, nullptr);
            return;
        }
        const AccessTree& tree = *last_tree_;

        // Accessible interface.
        if (method_name == "GetRoleName" || method_name == "GetLocalizedName") {
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(s)", atspi_role_name(*node)));
            return;
        }
        if (method_name == "GetRole") {
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(u)", atspi_role_number(*node)));
            return;
        }
        if (method_name == "GetName") {
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(s)", node->label.c_str()));
            return;
        }
        if (method_name == "GetDescription") {
            g_dbus_method_invocation_return_value(invocation, g_variant_new("(s)", ""));
            return;
        }
        if (method_name == "GetState") {
            std::uint64_t state =
                ATSPI_STATE_VISIBLE | ATSPI_STATE_SHOWING | ATSPI_STATE_ENABLED
                | ATSPI_STATE_SENSITIVE;
            if (node->id == root_id()) {
                state |= ATSPI_STATE_ACTIVE;
            } else {
                if (node->action_focus) {
                    state |= ATSPI_STATE_FOCUSABLE;
                }
                if (tree.focus == node->id) {
                    state |= ATSPI_STATE_FOCUSED;
                }
                if (node->toggled && *node->toggled) {
                    state |= ATSPI_STATE_CHECKED;
                }
                if (node->selected && *node->selected) {
                    state |= ATSPI_STATE_SELECTED;
                }
                if (node->expanded) {
                    state |= ATSPI_STATE_EXPANDED | ATSPI_STATE_EXPANDABLE;
                }
                if (role_text_input(node->role)) {
                    state |= ATSPI_STATE_EDITABLE | ATSPI_STATE_SINGLE_LINE;
                }
            }
            g_dbus_method_invocation_return_value(
                invocation,
                g_variant_new(
                    "((uu))", static_cast<guint32>(state & 0xFFFFFFFFu),
                    static_cast<guint32>(state >> 32)));
            return;
        }
        if (method_name == "GetAttributes") {
            GVariantBuilder builder;
            g_variant_builder_init(&builder, G_VARIANT_TYPE("a{ss}"));
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(a{ss})", &builder));
            return;
        }
        if (method_name == "GetApplication") {
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(o)", app_path()));
            return;
        }
        if (method_name == "GetInterfaces") {
            GVariantBuilder builder;
            g_variant_builder_init(&builder, G_VARIANT_TYPE("as"));
            g_variant_builder_add(&builder, "s", "org.a11y.atspi.Accessible");
            g_variant_builder_add(&builder, "s", "org.a11y.atspi.Component");
            if (node->action_click || node->action_focus || node->action_increment
                || node->action_set_value || node->action_replace_selection) {
                g_variant_builder_add(&builder, "s", "org.a11y.atspi.Action");
            }
            if (node->numeric) {
                g_variant_builder_add(&builder, "s", "org.a11y.atspi.Value");
            }
            if (role_text_input(node->role)
                || (node->role == Role::Label && !node->value.empty())) {
                g_variant_builder_add(&builder, "s", "org.a11y.atspi.Text");
            }
            if (node->id == root_id()) {
                g_variant_builder_add(&builder, "s", "org.a11y.atspi.Socket");
            }
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(as)", &builder));
            return;
        }
        if (method_name == "GetChildCount") {
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(i)", static_cast<gint32>(node->children.size())));
            return;
        }
        if (method_name == "GetChildAtIndex") {
            gint32 index = 0;
            g_variant_get(parameters, "(i)", &index);
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(o)", child_path(*node, index).c_str()));
            return;
        }
        if (method_name == "GetChildren") {
            GVariantBuilder builder;
            g_variant_builder_init(&builder, G_VARIANT_TYPE("ao"));
            for (std::size_t i = 0; i < node->children.size(); ++i) {
                g_variant_builder_add(
                    &builder, "o", child_path(*node, static_cast<gint32>(i)).c_str());
            }
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(ao)", &builder));
            return;
        }
        if (method_name == "GetIndexInParent") {
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(i)", index_in_parent(tree, *node)));
            return;
        }
        if (method_name == "GetParent") {
            const std::string parent = parent_path(tree, *node);
            g_dbus_method_invocation_return_value(
                invocation,
                g_variant_new("((so))", parent.c_str(), "org.a11y.atspi.Accessible"));
            return;
        }

        // Component interface.
        if (method_name == "GetExtents") {
            guint coord_type = 0;
            g_variant_get(parameters, "(u)", &coord_type);
            (void)coord_type;
            const Rect& r = node->rect;
            g_dbus_method_invocation_return_value(
                invocation,
                g_variant_new(
                    "((iiii))", static_cast<gint32>(r.min.x * tree.pixels_per_point),
                    static_cast<gint32>(r.min.y * tree.pixels_per_point),
                    static_cast<gint32>(r.width() * tree.pixels_per_point),
                    static_cast<gint32>(r.height() * tree.pixels_per_point)));
            return;
        }
        if (method_name == "GetPosition") {
            g_dbus_method_invocation_return_value(
                invocation,
                g_variant_new(
                    "((ii))", static_cast<gint32>(node->rect.min.x * tree.pixels_per_point),
                    static_cast<gint32>(node->rect.min.y * tree.pixels_per_point)));
            return;
        }
        if (method_name == "GetSize") {
            g_dbus_method_invocation_return_value(
                invocation,
                g_variant_new(
                    "((ii))", static_cast<gint32>(node->rect.width() * tree.pixels_per_point),
                    static_cast<gint32>(node->rect.height() * tree.pixels_per_point)));
            return;
        }
        if (method_name == "Contains" || method_name == "GetAccessibleAtPoint") {
            if (method_name == "GetAccessibleAtPoint") {
                g_dbus_method_invocation_return_value(
                    invocation, g_variant_new("(o)", root_path()));
            } else {
                g_dbus_method_invocation_return_value(
                    invocation, g_variant_new("(b)", FALSE));
            }
            return;
        }
        if (method_name == "GrabFocus") {
            if (node->id != root_id()) {
                requests_.emplace_back(node->id, Action::focus());
                g_dbus_method_invocation_return_value(
                    invocation, g_variant_new("(b)", TRUE));
            } else {
                g_dbus_method_invocation_return_value(
                    invocation, g_variant_new("(b)", FALSE));
            }
            return;
        }

        // Action interface.
        if (method_name == "GetActions") {
            GVariantBuilder builder;
            g_variant_builder_init(&builder, G_VARIANT_TYPE("a(sss)"));
            if (node->id != root_id()) {
                if (node->action_click) {
                    g_variant_builder_add(&builder, "(sss)", "click", "Click", "");
                }
                if (node->action_focus) {
                    g_variant_builder_add(&builder, "(sss)", "focus", "Focus", "");
                }
                if (node->action_increment) {
                    g_variant_builder_add(&builder, "(sss)", "increment", "Increment", "");
                    g_variant_builder_add(&builder, "(sss)", "decrement", "Decrement", "");
                }
            }
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(a(sss))", &builder));
            return;
        }
        if (method_name == "GetName" || method_name == "GetDescription"
            || method_name == "GetKeyBinding") {
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(s)", ""));
            return;
        }
        if (method_name == "DoAction") {
            gint32 index = 0;
            g_variant_get(parameters, "(i)", &index);
            if (node->id != root_id()) {
                int i = 0;
                if (node->action_click) {
                    if (index == i) {
                        requests_.emplace_back(node->id, Action::click());
                    }
                    ++i;
                }
                if (node->action_focus) {
                    if (index == i) {
                        requests_.emplace_back(node->id, Action::focus());
                    }
                    ++i;
                }
                if (node->action_increment) {
                    if (index == i) {
                        requests_.emplace_back(node->id, Action::increment());
                    }
                    ++i;
                    if (index == i) {
                        requests_.emplace_back(node->id, Action::decrement());
                    }
                }
            }
            g_dbus_method_invocation_return_value(invocation, g_variant_new("(b)", TRUE));
            return;
        }

        // Value interface: AT-SPI reads properties through org.freedesktop.DBus.Properties.
        if (method_name == "Get") {
            const gchar* interface = nullptr;
            const gchar* property = nullptr;
            g_variant_get(parameters, "(&s&s)", &interface, &property);
            (void)interface;
            double value = 0.0;
            if (node->numeric) {
                value = node->numeric->value;
            }
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(v)", g_variant_new_double(value)));
            return;
        }

        // Text interface.
        if (method_name == "GetCharacterCount") {
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(i)", static_cast<gint32>(node->value.size())));
            return;
        }
        if (method_name == "GetText") {
            gint32 start = 0;
            gint32 end = 0;
            g_variant_get(parameters, "(ii)", &start, &end);
            start = std::clamp<gint32>(start, 0, static_cast<gint32>(node->value.size()));
            end = std::clamp<gint32>(end, 0, static_cast<gint32>(node->value.size()));
            if (end < start) {
                std::swap(start, end);
            }
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(s)", node->value.substr(start, end - start).c_str()));
            return;
        }
        if (method_name == "GetCaretOffset") {
            g_dbus_method_invocation_return_value(invocation, g_variant_new("(i)", 0));
            return;
        }

        // EditableText interface.
        if (method_name == "SetTextContents") {
            const gchar* text = nullptr;
            g_variant_get(parameters, "(&s)", &text);
            if (role_text_input(node->role)) {
                requests_.emplace_back(node->id, Action::set_value(text));
            }
            g_dbus_method_invocation_return_value(invocation, g_variant_new("(b)", TRUE));
            return;
        }

        // Socket interface.
        if (method_name == "Embed") {
            const gchar* parent_path = nullptr;
            g_variant_get(parameters, "(&o)", &parent_path);
            embedded_parent_ = parent_path;
            g_dbus_method_invocation_return_value(invocation, nullptr);
            return;
        }

        g_dbus_method_invocation_return_value(invocation, nullptr);
    }

    // ----- tree helpers -----

    std::string child_path(const AccessNode& parent, gint32 index) const {
        if (index < 0 || static_cast<std::size_t>(index) >= parent.children.size()) {
            return "/org/a11y/atspi/null";
        }
        const Id child = parent.children[static_cast<std::size_t>(index)];
        if (const NodeObject* object = object_of_id(child)) {
            return object->path;
        }
        return "/org/a11y/atspi/null";
    }

    gint32 index_in_parent(const AccessTree& tree, const AccessNode& node) const {
        if (node.id == root_id()) {
            return 0;
        }
        for (const AccessNode& candidate : tree.nodes) {
            for (std::size_t i = 0; i < candidate.children.size(); ++i) {
                if (candidate.children[i] == node.id) {
                    return static_cast<gint32>(i);
                }
            }
        }
        return 0;
    }

    std::string parent_path(const AccessTree& tree, const AccessNode& node) const {
        if (node.id == root_id()) {
            // The registry embedded us: the desktop is our parent.
            return embedded_parent_;
        }
        for (const AccessNode& candidate : tree.nodes) {
            for (const Id& child : candidate.children) {
                if (child == node.id) {
                    if (const NodeObject* object = object_of_id(candidate.id)) {
                        return object->path;
                    }
                    return root_path();
                }
            }
        }
        return root_path();
    }

    // ----- state -----

    GDBusConnection* session_ = nullptr;
    guint session_watch_id_ = 0;
    bool session_failed_ = false;
    GDBusConnection* a11y_bus_ = nullptr;
    std::optional<AccessTree> last_tree_;
    std::unordered_map<std::uint64_t, NodeObject> objects_;
    std::unordered_map<std::string, std::uint64_t> objects_by_path_;
    std::uint64_t next_path_counter_ = 1;
    std::string embedded_parent_ = "/org/a11y/atspi/null";
    std::vector<std::pair<Id, Action>> requests_;
};

const GDBusInterfaceVTable AtspiAdapter::k_vtable = {
    &AtspiAdapter::on_method_call, nullptr, nullptr, nullptr};

}  // namespace

std::unique_ptr<AccessAdapter> make_atspi_adapter() {
    return std::make_unique<AtspiAdapter>();
}

#else

std::unique_ptr<AccessAdapter> make_atspi_adapter() {
    return nullptr;
}

#endif

std::unique_ptr<AccessAdapter> AccessAdapter::create(void* sdl_window, void* native_window) {
    (void)sdl_window;
    (void)native_window;
#if defined(__linux__)
    return make_atspi_adapter();
#else
    return nullptr;
#endif
}

}  // namespace fluido
