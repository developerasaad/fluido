// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "object.hpp"

#include <glib.h>
#include <gio/gio.h>

#include <algorithm>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "adapter.hpp"

#include "atspi_interfaces_xml.hpp"

namespace fluido::linux_host::atspi {

namespace {

// The UTF-8 code point count of a string.
std::int32_t utf8_length(const std::string& text) {
    std::int32_t count = 0;
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        std::size_t width = 1;
        if ((lead & 0x80U) == 0U) {
            width = 1;
        } else if ((lead & 0xE0U) == 0xC0U) {
            width = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
            width = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
            width = 4;
        }
        i += width;
        ++count;
    }
    return count;
}

// The byte offset of a code point index within the text (clamped).
std::size_t utf8_byte_of(const std::string& text, std::int32_t offset) {
    if (offset <= 0) {
        return 0;
    }
    std::int32_t count = 0;
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        std::size_t width = 1;
        if ((lead & 0x80U) == 0U) {
            width = 1;
        } else if ((lead & 0xE0U) == 0xC0U) {
            width = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
            width = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
            width = 4;
        }
        if (count == offset) {
            return i;
        }
        i += width;
        ++count;
    }
    return text.size();
}

// The code point index of a byte offset (clamped).
std::int32_t utf8_cp_of(const std::string& text, std::size_t byte) {
    if (byte >= text.size()) {
        return utf8_length(text);
    }
    std::int32_t count = 0;
    for (std::size_t i = 0; i < byte;) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        std::size_t width = 1;
        if ((lead & 0x80U) == 0U) {
            width = 1;
        } else if ((lead & 0xE0U) == 0xC0U) {
            width = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
            width = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
            width = 4;
        }
        i += width;
        ++count;
    }
    return count;
}

// The UTF-32 code point at a byte offset (0 when out of range); the
// UTF-8 lead payload decoding without validation (the served text is
// validated UTF-8 upstream).
std::uint32_t utf32_at(const std::string& text, std::size_t byte) {
    if (byte >= text.size()) {
        return 0;
    }
    const unsigned char lead = static_cast<unsigned char>(text[byte]);
    if ((lead & 0x80U) == 0U) {
        return lead;
    }
    const auto at = [&text](std::size_t i) {
        return i < text.size()
                   ? static_cast<unsigned char>(text[i])
                   : static_cast<unsigned char>(0U);
    };
    if ((lead & 0xE0U) == 0xC0U) {
        return (static_cast<std::uint32_t>(lead & 0x1FU) << 6U) |
               (at(byte + 1) & 0x3FU);
    }
    if ((lead & 0xF0U) == 0xE0U) {
        return (static_cast<std::uint32_t>(lead & 0x0FU) << 12U) |
               ((at(byte + 1) & 0x3FU) << 6U) | (at(byte + 2) & 0x3FU);
    }
    return (static_cast<std::uint32_t>(lead & 0x07U) << 18U) |
           ((at(byte + 1) & 0x3FU) << 12U) |
           ((at(byte + 2) & 0x3FU) << 6U) | (at(byte + 3) & 0x3FU);
}

std::string object_path_string(const gchar* path) {
    return path == nullptr ? std::string() : std::string(path);
}

// Looks up one served node under the core lock; nullopt when the path is
// not of the committed generation (a removed object's stale call).
std::optional<BusNode> node_at(AdapterCore& core, const gchar* path) {
    std::lock_guard<std::mutex> guard(core.lock);
    if (core.table == nullptr) {
        return std::nullopt;
    }
    const auto found = core.table->nodes.find(object_path_string(path));
    if (found == core.table->nodes.end()) {
        return std::nullopt;
    }
    return found->second;
}

bool is_root_path(const AdapterCore& core, const gchar* path) {
    return core.root_path == object_path_string(path);
}

void return_error(GDBusMethodInvocation* invocation,
                  const char* message) {
    g_dbus_method_invocation_return_dbus_error(
        invocation, "org.a11y.atspi.Error", message);
}

// The (bus name, object path) reference of one node copy's parent; the
// surface roots' parent is the application root.
GVariant* parent_variant(const AdapterCore& core, const BusNode& node) {
    const std::string& parent =
        node.parent_path.empty() ? core.root_path : node.parent_path;
    return g_variant_new("(so)", core.unique_name.c_str(), parent.c_str());
}

// The canonical protocol role name of a role value: the enum nick with
// hyphens turned into spaces (atspi_role_get_name of at-spi2-core
// 2.58.0: g_enum_get_value(...)->value_nick through _atspi_name_compat).
const char* role_name_of(std::uint32_t role) {
    switch (static_cast<AtspiRole>(role)) {
    case AtspiRole::Invalid: return "invalid";
    case AtspiRole::CheckBox: return "check box";
    case AtspiRole::Image: return "image";
    case AtspiRole::Label: return "label";
    case AtspiRole::Menu: return "menu";
    case AtspiRole::MenuItem: return "menu item";
    case AtspiRole::PageTabList: return "page tab list";
    case AtspiRole::Panel: return "panel";
    case AtspiRole::PasswordText: return "password text";
    case AtspiRole::Button: return "button";
    case AtspiRole::ScrollPane: return "scroll pane";
    case AtspiRole::Separator: return "separator";
    case AtspiRole::Slider: return "slider";
    case AtspiRole::Text: return "text";
    case AtspiRole::ToggleButton: return "toggle button";
    case AtspiRole::Application: return "application";
    case AtspiRole::Entry: return "entry";
    case AtspiRole::Grouping: return "grouping";
    case AtspiRole::Filler: return "filler";
    }
    return "unknown";
}

// The interfaces one node serves, in the protocol's discovery order.
std::vector<std::string> interfaces_of(const BusNode& node) {
    std::vector<std::string> list;
    list.emplace_back("org.a11y.atspi.Accessible");
    list.emplace_back("org.a11y.atspi.Component");
    if (!node.actions.empty()) {
        list.emplace_back("org.a11y.atspi.Action");
    }
    if (node.has_value || node.has_range) {
        list.emplace_back("org.a11y.atspi.Value");
    }
    if (node.serves_text) {
        list.emplace_back("org.a11y.atspi.Text");
    }
    if (node.serves_editable_text) {
        list.emplace_back("org.a11y.atspi.EditableText");
    }
    return list;
}

void dispatch_action(AdapterCore& core, const BusNode& node,
                    SemanticActionId action,
                    std::optional<double> value = std::nullopt,
                    std::optional<std::string> text = std::nullopt,
                    std::optional<std::uint32_t> start = std::nullopt,
                    std::optional<std::uint32_t> end = std::nullopt) {
    if (core.dispatch == nullptr) {
        return;
    }
    AccessibilityAction request;
    request.target = node.id;
    request.action = action;
    request.value = std::move(value);
    request.text = std::move(text);
    request.text_start = start;
    request.text_end = end;
    core.dispatch(node.surface, request);
}

// The child reference list of a served node (or the root's surface
// list) as the protocol's a(so) array.
GVariant* children_variant(AdapterCore& core, const gchar* path,
                          const BusNode* node) {
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("a(so)"));
    std::vector<std::string> children;
    if (is_root_path(core, path)) {
        std::lock_guard<std::mutex> guard(core.lock);
        if (core.table != nullptr) {
            children = core.table->surface_roots;
        }
    } else if (node != nullptr) {
        children = node->children;
    }
    for (const std::string& child : children) {
        g_variant_builder_add(&builder, "(so)", core.unique_name.c_str(),
                              child.c_str());
    }
    return g_variant_builder_end(&builder);
}

// --- The Accessible interface ---------------------------------------------------

void handle_accessible_method(AdapterCore& core, const gchar* path,
                              const gchar* method, GVariant* parameters,
                              GDBusMethodInvocation* invocation) {
    if (g_strcmp0(method, "GetChildAtIndex") == 0) {
        std::int32_t index = 0;
        g_variant_get(parameters, "(i)", &index);
        std::vector<std::string> children;
        if (is_root_path(core, path)) {
            std::lock_guard<std::mutex> guard(core.lock);
            if (core.table != nullptr) {
                children = core.table->surface_roots;
            }
        } else {
            const std::optional<BusNode> node = node_at(core, path);
            if (node.has_value()) {
                children = node->children;
            }
        }
        if (index < 0 ||
            static_cast<std::size_t>(index) >= children.size()) {
            return_error(invocation, "index out of range");
            return;
        }
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("((so))",
                                     core.unique_name.c_str(),
                                     children[index].c_str()));
        return;
    }
    if (g_strcmp0(method, "GetChildren") == 0) {
        const std::optional<BusNode> node = node_at(core, path);
        // children_variant returns the built array GVariant; the @
        // prefix passes it through directly. Passing a built variant
        // where g_variant_new's array format expects a GVariantBuilder
        // made the first real GetChildren on the root abort the process
        // (caught by the independent client of run 50830489929).
        g_dbus_method_invocation_return_value(
            invocation,
            g_variant_new("(@a(so))",
                          children_variant(core, path,
                                           node.has_value() ? &*node
                                                            : nullptr)));
        return;
    }
    if (g_strcmp0(method, "GetIndexInParent") == 0) {
        const std::optional<BusNode> node = node_at(core, path);
        g_dbus_method_invocation_return_value(
            invocation,
            g_variant_new("(i)",
                          node.has_value() ? node->index_in_parent : 0));
        return;
    }
    if (g_strcmp0(method, "GetRelationSet") == 0) {
        // No labelled-by/controller relations in this phase's model; the
        // empty set is the honest answer.
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("a(ua(so))"));
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(a(ua(so)))", &builder));
        return;
    }
    if (g_strcmp0(method, "GetRole") == 0) {
        std::uint32_t role = static_cast<std::uint32_t>(AtspiRole::Invalid);
        if (is_root_path(core, path)) {
            role = static_cast<std::uint32_t>(AtspiRole::Application);
        } else {
            const std::optional<BusNode> node = node_at(core, path);
            if (node.has_value()) {
                role = node->role;
            }
        }
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(u)", role));
        return;
    }
    if (g_strcmp0(method, "GetRoleName") == 0 ||
        g_strcmp0(method, "GetLocalizedRoleName") == 0) {
        std::uint32_t role = 0;
        if (is_root_path(core, path)) {
            role = static_cast<std::uint32_t>(AtspiRole::Application);
        } else {
            const std::optional<BusNode> node = node_at(core, path);
            if (node.has_value()) {
                role = node->role;
            }
        }
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(s)", role_name_of(role)));
        return;
    }
    if (g_strcmp0(method, "GetState") == 0) {
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("au"));
        if (is_root_path(core, path)) {
            g_variant_builder_add(&builder, "u",
                                  static_cast<std::uint32_t>(
                                      AtspiState::Active));
            g_variant_builder_add(&builder, "u",
                                  static_cast<std::uint32_t>(
                                      AtspiState::Enabled));
            g_variant_builder_add(&builder, "u",
                                  static_cast<std::uint32_t>(
                                      AtspiState::Visible));
        } else {
            const std::optional<BusNode> node = node_at(core, path);
            if (node.has_value()) {
                for (const std::uint32_t state : node->states) {
                    g_variant_builder_add(&builder, "u", state);
                }
            }
        }
        // The protocol's required au array (the historical port returned
        // a wrong (uu) tuple; the recorded defect is not repeated).
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(au)", &builder));
        return;
    }
    if (g_strcmp0(method, "GetAttributes") == 0) {
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("a{ss}"));
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(a{ss})", &builder));
        return;
    }
    if (g_strcmp0(method, "GetApplication") == 0) {
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("((so))", core.unique_name.c_str(),
                                      core.root_path.c_str()));
        return;
    }
    if (g_strcmp0(method, "GetInterfaces") == 0) {
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("as"));
        if (is_root_path(core, path)) {
            g_variant_builder_add(&builder, "s",
                                  "org.a11y.atspi.Accessible");
            g_variant_builder_add(&builder, "s",
                                  "org.a11y.atspi.Application");
        } else {
            const std::optional<BusNode> node = node_at(core, path);
            if (node.has_value()) {
                for (const std::string& iface : interfaces_of(*node)) {
                    g_variant_builder_add(&builder, "s", iface.c_str());
                }
            }
        }
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(as)", &builder));
        return;
    }
    return_error(invocation, "unknown Accessible method");
}

GVariant* handle_accessible_property(AdapterCore& core,
                                     const gchar* path,
                                     const gchar* property, GError** error) {
    if (g_strcmp0(property, "Name") == 0) {
        if (is_root_path(core, path)) {
            std::lock_guard<std::mutex> guard(core.lock);
            return g_variant_new_string(
                core.options.application_name.c_str());
        }
        const std::optional<BusNode> node = node_at(core, path);
        if (!node.has_value()) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                        "unknown object");
            return nullptr;
        }
        return g_variant_new_string(node->name.c_str());
    }
    if (g_strcmp0(property, "Description") == 0 ||
        g_strcmp0(property, "HelpText") == 0) {
        const std::optional<BusNode> node = node_at(core, path);
        if (!node.has_value() && !is_root_path(core, path)) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                        "unknown object");
            return nullptr;
        }
        return g_variant_new_string(
            node.has_value() ? node->description.c_str() : "");
    }
    if (g_strcmp0(property, "Parent") == 0) {
        if (is_root_path(core, path)) {
            // The protocol's null parent: the application root itself.
            return g_variant_new("(so)", "", "/org/a11y/atspi/null");
        }
        const std::optional<BusNode> node = node_at(core, path);
        if (!node.has_value()) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                        "unknown object");
            return nullptr;
        }
        return parent_variant(core, *node);
    }
    if (g_strcmp0(property, "ChildCount") == 0) {
        std::int32_t count = 0;
        if (is_root_path(core, path)) {
            std::lock_guard<std::mutex> guard(core.lock);
            count = core.table == nullptr
                        ? 0
                        : static_cast<std::int32_t>(
                              core.table->surface_roots.size());
        } else {
            const std::optional<BusNode> node = node_at(core, path);
            if (node.has_value()) {
                count = static_cast<std::int32_t>(node->children.size());
            }
        }
        return g_variant_new_int32(count);
    }
    if (g_strcmp0(property, "Locale") == 0) {
        std::lock_guard<std::mutex> guard(core.lock);
        return g_variant_new_string(core.options.locale.c_str());
    }
    if (g_strcmp0(property, "AccessibleId") == 0) {
        const std::optional<BusNode> node = node_at(core, path);
        if (!node.has_value()) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                        "unknown object");
            return nullptr;
        }
        return g_variant_new_string(
            ("view-" + std::to_string(node->id.slot) + "-" +
             std::to_string(node->id.generation) + "-" +
             std::to_string(node->id.part))
                .c_str());
    }
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "unknown property");
    return nullptr;
}

// --- The Component interface ---------------------------------------------------

void handle_component_method(AdapterCore& core, const BusNode& node,
                             const gchar* method, GVariant* parameters,
                             GDBusMethodInvocation* invocation) {
    if (g_strcmp0(method, "Contains") == 0) {
        std::int32_t x = 0;
        std::int32_t y = 0;
        g_variant_get(parameters, "(iiu)", &x, &y, nullptr);
        const bool contains = node.bounds.contains(
            Point{static_cast<float>(x), static_cast<float>(y)});
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(b)", contains));
        return;
    }
    if (g_strcmp0(method, "GetAccessibleAtPoint") == 0) {
        std::int32_t x = 0;
        std::int32_t y = 0;
        g_variant_get(parameters, "(iiu)", &x, &y, nullptr);
        // The deepest committed node of that surface containing the
        // point wins; the point is in window coordinates (Wayland has no
        // global ones - the documented coordinate limitation of this
        // platform).
        std::optional<BusNode> hit;
        {
            std::lock_guard<std::mutex> guard(core.lock);
            if (core.table != nullptr) {
                for (const auto& [node_path, candidate] :
                     core.table->nodes) {
                    if (candidate.surface == node.surface &&
                        candidate.bounds.contains(
                            Point{static_cast<float>(x),
                                  static_cast<float>(y)})) {
                        if (!hit.has_value() ||
                            candidate.children.size() <
                                hit->children.size()) {
                            hit = candidate;
                        }
                    }
                }
            }
        }
        if (hit.has_value()) {
            g_dbus_method_invocation_return_value(
                invocation,
                g_variant_new("((so))", core.unique_name.c_str(),
                              hit->path.c_str()));
        } else {
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("((so))", "",
                                          "/org/a11y/atspi/null"));
        }
        return;
    }
    if (g_strcmp0(method, "GetExtents") == 0) {
        g_variant_get(parameters, "(u)", nullptr);
        // Window-relative extents: surface-logical coordinates are the
        // window's own space, the honest answer for every coordinate
        // type of this platform.
        g_dbus_method_invocation_return_value(
            invocation,
            g_variant_new("((iiii))",
                          static_cast<gint32>(node.bounds.left()),
                          static_cast<gint32>(node.bounds.top()),
                          static_cast<gint32>(node.bounds.size.width),
                          static_cast<gint32>(node.bounds.size.height)));
        return;
    }
    if (g_strcmp0(method, "GetPosition") == 0) {
        g_variant_get(parameters, "(u)", nullptr);
        g_dbus_method_invocation_return_value(
            invocation,
            g_variant_new("(ii)",
                          static_cast<gint32>(node.bounds.left()),
                          static_cast<gint32>(node.bounds.top())));
        return;
    }
    if (g_strcmp0(method, "GetSize") == 0) {
        g_dbus_method_invocation_return_value(
            invocation,
            g_variant_new("(ii)",
                          static_cast<gint32>(node.bounds.size.width),
                          static_cast<gint32>(node.bounds.size.height)));
        return;
    }
    if (g_strcmp0(method, "GetLayer") == 0) {
        // AtspiComponentLayer: every served node is an ordinary widget
        // of the window (3); no MDI/popups of a foreign stack.
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(u)", 3));
        return;
    }
    if (g_strcmp0(method, "GetMDIZOrder") == 0) {
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(n)", 0));
        return;
    }
    if (g_strcmp0(method, "GrabFocus") == 0) {
        dispatch_action(core, node, SemanticActionId::Focus);
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(b)", TRUE));
        return;
    }
    if (g_strcmp0(method, "GetAlpha") == 0) {
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(d)", 1.0));
        return;
    }
    if (g_strcmp0(method, "SetExtents") == 0 ||
        g_strcmp0(method, "SetPosition") == 0 ||
        g_strcmp0(method, "SetSize") == 0 ||
        g_strcmp0(method, "ScrollTo") == 0 ||
        g_strcmp0(method, "ScrollToPoint") == 0) {
        // Compositor-owned geometry and view-owned scrolling: the honest
        // refusal for bus-initiated manipulation.
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(b)", FALSE));
        return;
    }
    return_error(invocation, "unknown Component method");
}

// --- The Action interface ------------------------------------------------------

void handle_action_method(AdapterCore& core, const BusNode& node,
                          const gchar* method, GVariant* parameters,
                          GDBusMethodInvocation* invocation) {
    if (g_strcmp0(method, "GetName") == 0 ||
        g_strcmp0(method, "GetLocalizedName") == 0 ||
        g_strcmp0(method, "GetDescription") == 0 ||
        g_strcmp0(method, "GetKeyBinding") == 0) {
        std::int32_t index = 0;
        g_variant_get(parameters, "(i)", &index);
        if (index < 0 ||
            static_cast<std::size_t>(index) >= node.actions.size()) {
            return_error(invocation, "action index out of range");
            return;
        }
        const bool named = g_strcmp0(method, "GetName") == 0 ||
                           g_strcmp0(method, "GetLocalizedName") == 0;
        const std::string answer =
            named ? node.actions[index].first : std::string();
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(s)", answer.c_str()));
        return;
    }
    if (g_strcmp0(method, "GetActions") == 0) {
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("a(sss)"));
        for (const auto& [name, action] : node.actions) {
            (void)action;
            g_variant_builder_add(&builder, "(sss)", name.c_str(),
                                  name.c_str(), "");
        }
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(a(sss))", &builder));
        return;
    }
    if (g_strcmp0(method, "DoAction") == 0) {
        std::int32_t index = 0;
        g_variant_get(parameters, "(i)", &index);
        if (index < 0 ||
            static_cast<std::size_t>(index) >= node.actions.size()) {
            return_error(invocation, "action index out of range");
            return;
        }
        dispatch_action(core, node, node.actions[index].second);
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(b)", TRUE));
        return;
    }
    return_error(invocation, "unknown Action method");
}

// --- The Text / EditableText interfaces ------------------------------------------

// One string-bounded range of the served text (code point units).
struct TextRange {
    std::string text;
    std::int32_t start = 0;
    std::int32_t end = 0;
};

TextRange character_range(const std::string& text,
                          std::int32_t offset) {
    const std::int32_t total = utf8_length(text);
    const std::int32_t clamped =
        std::clamp<std::int32_t>(offset, 0, total);
    const std::size_t byte = utf8_byte_of(text, clamped);
    TextRange range;
    range.start = clamped;
    range.end = clamped + (byte < text.size() ? 1 : 0);
    if (byte < text.size()) {
        const unsigned char lead = static_cast<unsigned char>(text[byte]);
        std::size_t width = 1;
        if ((lead & 0x80U) == 0U) {
            width = 1;
        } else if ((lead & 0xE0U) == 0xC0U) {
            width = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
            width = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
            width = 4;
        }
        range.text = text.substr(byte, width);
    }
    return range;
}

// The range of one boundary type at an offset. CHAR and the whole-text
// LINE/PARAGRAPH are honest for this toolkit's single-line fields;
// word/sentence granularity belongs to the text engine and refuses.
bool boundary_range(const std::string& text, std::int32_t offset,
                    std::uint32_t boundary, TextRange& range) {
    const std::int32_t total = utf8_length(text);
    const std::int32_t clamped =
        std::clamp<std::int32_t>(offset, 0, total);
    switch (boundary) {
    case 0: // CHAR
        range = character_range(text, clamped);
        return true;
    case 3: // LINE
    case 4: // PARAGRAPH: single-line fields; the whole committed text
        range.text = text;
        range.start = 0;
        range.end = total;
        return true;
    default: // WORD, SENTENCE, WORD_END, SENTENCE_END
        return false;
    }
}

void handle_text_method(AdapterCore& core, const BusNode& node,
                        const gchar* method, GVariant* parameters,
                        GDBusMethodInvocation* invocation) {
    const std::string& text = node.text_value;
    const std::int32_t length = utf8_length(text);
    if (g_strcmp0(method, "GetText") == 0) {
        std::int32_t start = 0;
        std::int32_t end = 0;
        g_variant_get(parameters, "(ii)", &start, &end);
        start = std::clamp<std::int32_t>(start, 0, length);
        end = std::clamp<std::int32_t>(end, start, length);
        const std::string range = text.substr(
            utf8_byte_of(text, start),
            utf8_byte_of(text, end) - utf8_byte_of(text, start));
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(s)", range.c_str()));
        return;
    }
    if (g_strcmp0(method, "GetStringAtOffset") == 0 ||
        g_strcmp0(method, "GetTextAtOffset") == 0 ||
        g_strcmp0(method, "GetTextBeforeOffset") == 0 ||
        g_strcmp0(method, "GetTextAfterOffset") == 0) {
        std::int32_t offset = 0;
        std::uint32_t boundary = 0;
        g_variant_get(parameters, "(iu)", &offset, &boundary);
        TextRange range;
        if (!boundary_range(text, offset, boundary, range)) {
            return_error(
                invocation,
                "boundary granularity not supported by this adapter");
            return;
        }
        const std::string& name = method;
        if (name == "GetTextBeforeOffset") {
            const std::size_t before = utf8_byte_of(text, range.start);
            range.text = text.substr(0, before);
            range.end = range.start;
            range.start = 0;
        } else if (name == "GetTextAfterOffset") {
            const std::size_t after = utf8_byte_of(text, range.end);
            range.text = text.substr(after);
            range.start = range.end;
            range.end = length;
        }
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(sii)", range.text.c_str(),
                                      range.start, range.end));
        return;
    }
    if (g_strcmp0(method, "SetCaretOffset") == 0) {
        std::int32_t offset = 0;
        g_variant_get(parameters, "(i)", &offset);
        offset = std::clamp<std::int32_t>(offset, 0, length);
        if (!node.serves_editable_text) {
            g_dbus_method_invocation_return_value(
                invocation, g_variant_new("(b)", FALSE));
            return;
        }
        const std::size_t byte = utf8_byte_of(text, offset);
        dispatch_action(core, node, SemanticActionId::MoveCaret,
                        std::nullopt, std::nullopt,
                        static_cast<std::uint32_t>(byte),
                        static_cast<std::uint32_t>(byte));
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(b)", TRUE));
        return;
    }
    if (g_strcmp0(method, "GetCharacterAtOffset") == 0) {
        std::int32_t offset = 0;
        g_variant_get(parameters, "(i)", &offset);
        offset = std::clamp<std::int32_t>(offset, 0, length);
        g_dbus_method_invocation_return_value(
            invocation,
            g_variant_new("(i)", utf32_at(text, utf8_byte_of(text, offset))));
        return;
    }
    if (g_strcmp0(method, "GetAttributeValue") == 0) {
        g_variant_get(parameters, "(is)", nullptr, nullptr);
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(s)", ""));
        return;
    }
    if (g_strcmp0(method, "GetAttributes") == 0) {
        std::int32_t offset = 0;
        g_variant_get(parameters, "(i)", &offset);
        offset = std::clamp<std::int32_t>(offset, 0, length);
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("a{ss}"));
        g_dbus_method_invocation_return_value(
            invocation,
            g_variant_new("(a{ss}ii)", &builder, offset, offset));
        return;
    }
    if (g_strcmp0(method, "GetDefaultAttributes") == 0 ||
        g_strcmp0(method, "GetDefaultAttributeSet") == 0) {
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("a{ss}"));
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(a{ss})", &builder));
        return;
    }
    if (g_strcmp0(method, "GetAttributeRun") == 0) {
        std::int32_t offset = 0;
        g_variant_get(parameters, "(ib)", &offset, nullptr);
        offset = std::clamp<std::int32_t>(offset, 0, length);
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("a{ss}"));
        g_dbus_method_invocation_return_value(
            invocation,
            g_variant_new("(a{ss}ii)", &builder, offset, offset));
        return;
    }
    if (g_strcmp0(method, "GetCharacterExtents") == 0) {
        g_variant_get(parameters, "(iu)", nullptr, nullptr);
        // Per-glyph bounds belong to the text engine; the semantic model
        // does not carry them. Empty extents are the honest fallback.
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(iiii)", 0, 0, 0, 0));
        return;
    }
    if (g_strcmp0(method, "GetOffsetAtPoint") == 0) {
        g_variant_get(parameters, "(iiu)", nullptr, nullptr, nullptr);
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(i)", -1));
        return;
    }
    if (g_strcmp0(method, "GetRangeExtents") == 0) {
        g_variant_get(parameters, "(iiu)", nullptr, nullptr, nullptr);
        g_dbus_method_invocation_return_value(
            invocation,
            g_variant_new("(iiii)",
                          static_cast<gint32>(node.bounds.left()),
                          static_cast<gint32>(node.bounds.top()),
                          static_cast<gint32>(node.bounds.size.width),
                          static_cast<gint32>(node.bounds.size.height)));
        return;
    }
    if (g_strcmp0(method, "GetNSelections") == 0) {
        const bool has = node.selection_end_byte > node.selection_start_byte;
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(i)", has ? 1 : 0));
        return;
    }
    if (g_strcmp0(method, "GetSelection") == 0) {
        std::int32_t selection = 0;
        g_variant_get(parameters, "(i)", &selection);
        if (selection != 0) {
            return_error(invocation, "no such selection");
            return;
        }
        g_dbus_method_invocation_return_value(
            invocation,
            g_variant_new("(ii)",
                          utf8_cp_of(text, node.selection_start_byte),
                          utf8_cp_of(text, node.selection_end_byte)));
        return;
    }
    if (g_strcmp0(method, "AddSelection") == 0 ||
        g_strcmp0(method, "RemoveSelection") == 0 ||
        g_strcmp0(method, "SetSelection") == 0) {
        // Selection manipulation is not a supported action of this
        // phase's semantic model; the honest refusal is false.
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(b)", FALSE));
        return;
    }
    if (g_strcmp0(method, "GetBoundedRanges") == 0) {
        g_variant_get(parameters, "(iiuuuu)", nullptr, nullptr, nullptr,
                      nullptr, nullptr, nullptr);
        GVariantBuilder builder;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("a(iisv)"));
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(a(iisv))", &builder));
        return;
    }
    if (g_strcmp0(method, "ScrollSubstringTo") == 0 ||
        g_strcmp0(method, "ScrollSubstringToPoint") == 0) {
        g_variant_get(parameters, "(iiu)", nullptr, nullptr, nullptr);
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(b)", FALSE));
        return;
    }
    return_error(invocation, "unknown Text method");
}

void handle_editable_text_method(AdapterCore& core, const BusNode& node,
                                 const gchar* method, GVariant* parameters,
                                 GDBusMethodInvocation* invocation) {
    if (!node.serves_editable_text) {
        return_error(invocation, "not an editable text object");
        return;
    }
    if (g_strcmp0(method, "SetTextContents") == 0) {
        const gchar* contents = nullptr;
        g_variant_get(parameters, "(s)", &contents);
        dispatch_action(core, node, SemanticActionId::SetText,
                        std::nullopt,
                        contents == nullptr ? std::string()
                                             : std::string(contents));
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(b)", TRUE));
        return;
    }
    if (g_strcmp0(method, "InsertText") == 0) {
        std::int32_t position = 0;
        const gchar* text = nullptr;
        std::int32_t count = 0;
        g_variant_get(parameters, "(isi)", &position, &text, &count);
        const std::string& value = node.text_value;
        position = std::clamp<std::int32_t>(
            position, 0, utf8_length(value));
        const std::uint32_t byte = static_cast<std::uint32_t>(
            utf8_byte_of(value, position));
        // The protocol's length is in code points of the utf-8 payload.
        const std::string inserted =
            text == nullptr
                ? std::string()
                : std::string(
                      text,
                      utf8_byte_of(std::string(text),
                                   std::clamp<std::int32_t>(count, 0,
                                                            utf8_length(
                                                                text))));
        dispatch_action(core, node, SemanticActionId::InsertText,
                        std::nullopt, inserted, byte,
                        byte + static_cast<std::uint32_t>(inserted.size()));
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(b)", TRUE));
        return;
    }
    if (g_strcmp0(method, "DeleteText") == 0) {
        std::int32_t start = 0;
        std::int32_t end = 0;
        g_variant_get(parameters, "(ii)", &start, &end);
        const std::string& value = node.text_value;
        const std::int32_t total = utf8_length(value);
        start = std::clamp<std::int32_t>(start, 0, total);
        end = std::clamp<std::int32_t>(end, start, total);
        dispatch_action(
            core, node, SemanticActionId::DeleteText, std::nullopt,
            std::nullopt,
            static_cast<std::uint32_t>(utf8_byte_of(value, start)),
            static_cast<std::uint32_t>(utf8_byte_of(value, end)));
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(b)", TRUE));
        return;
    }
    if (g_strcmp0(method, "CopyText") == 0 ||
        g_strcmp0(method, "CutText") == 0 ||
        g_strcmp0(method, "PasteText") == 0) {
        // Clipboard mediation belongs to the focused editing session's
        // host services, not to a bus-initiated edit; the honest refusal
        // is an error (the methods have no boolean return).
        return_error(
            invocation,
            "clipboard text exchange through the bus is not supported");
        return;
    }
    return_error(invocation, "unknown EditableText method");
}

// --- The Application interface (the root path only) ------------------------------

void handle_application_method(AdapterCore& core, const gchar* method,
                               GVariant* parameters,
                               GDBusMethodInvocation* invocation) {
    if (g_strcmp0(method, "GetLocale") == 0) {
        g_variant_get(parameters, "(u)", nullptr);
        std::lock_guard<std::mutex> guard(core.lock);
        g_dbus_method_invocation_return_value(
            invocation,
            g_variant_new("(s)", core.options.locale.c_str()));
        return;
    }
    if (g_strcmp0(method, "GetApplicationBusAddress") == 0) {
        std::lock_guard<std::mutex> guard(core.lock);
        g_dbus_method_invocation_return_value(
            invocation, g_variant_new("(s)", core.bus_address.c_str()));
        return;
    }
    return_error(invocation, "unknown Application method");
}

// --- The unified vtable entries ---------------------------------------------------

void method_dispatcher(GDBusConnection*, const gchar*,
                       const gchar* path, const gchar* interface,
                       const gchar* method, GVariant* parameters,
                       GDBusMethodInvocation* invocation,
                       gpointer user_data) {
    auto* core = static_cast<AdapterCore*>(user_data);
    const bool root = is_root_path(*core, path);
    if (g_strcmp0(interface, "org.a11y.atspi.Accessible") == 0) {
        handle_accessible_method(*core, path, method, parameters,
                                 invocation);
        return;
    }
    if (g_strcmp0(interface, "org.a11y.atspi.Application") == 0) {
        if (root) {
            handle_application_method(*core, method, parameters,
                                      invocation);
        } else {
            return_error(
                invocation, "the Application interface exists on the root");
        }
        return;
    }
    if (g_strcmp0(interface, "org.a11y.atspi.Component") == 0 ||
        g_strcmp0(interface, "org.a11y.atspi.Action") == 0 ||
        g_strcmp0(interface, "org.a11y.atspi.Text") == 0 ||
        g_strcmp0(interface, "org.a11y.atspi.EditableText") == 0) {
        const std::optional<BusNode> node = node_at(*core, path);
        if (!node.has_value()) {
            return_error(invocation, "unknown object");
            return;
        }
        if (g_strcmp0(interface, "org.a11y.atspi.Component") == 0) {
            handle_component_method(*core, *node, method, parameters,
                                     invocation);
        } else if (g_strcmp0(interface, "org.a11y.atspi.Action") == 0) {
            handle_action_method(*core, *node, method, parameters,
                                 invocation);
        } else if (g_strcmp0(interface, "org.a11y.atspi.Text") == 0) {
            handle_text_method(*core, *node, method, parameters,
                               invocation);
        } else {
            handle_editable_text_method(*core, *node, method, parameters,
                                         invocation);
        }
        return;
    }
    if (g_strcmp0(interface, "org.a11y.atspi.Value") == 0) {
        // The Value interface is property-only.
        return_error(invocation, "the Value interface has no methods");
        return;
    }
    return_error(invocation, "unknown interface");
}

GVariant* property_dispatcher(GDBusConnection*, const gchar*,
                              const gchar* path, const gchar* interface,
                              const gchar* property, GError** error,
                              gpointer user_data) {
    auto* core = static_cast<AdapterCore*>(user_data);
    if (g_strcmp0(interface, "org.a11y.atspi.Accessible") == 0) {
        return handle_accessible_property(*core, path, property, error);
    }
    if (g_strcmp0(interface, "org.a11y.atspi.Application") == 0) {
        std::lock_guard<std::mutex> guard(core->lock);
        if (g_strcmp0(property, "Id") == 0) {
            return g_variant_new_int32(core->app_id);
        }
        if (g_strcmp0(property, "ToolkitName") == 0) {
            return g_variant_new_string(
                core->options.toolkit_name.c_str());
        }
        if (g_strcmp0(property, "Version") == 0) {
            return g_variant_new_string(
                core->options.toolkit_version.c_str());
        }
        if (g_strcmp0(property, "AtspiVersion") == 0) {
            return g_variant_new_string("2.0");
        }
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                    "unknown Application property");
        return nullptr;
    }
    if (g_strcmp0(interface, "org.a11y.atspi.Action") == 0 &&
        g_strcmp0(property, "NActions") == 0) {
        const std::optional<BusNode> node = node_at(*core, path);
        return g_variant_new_int32(
            node.has_value()
                ? static_cast<std::int32_t>(node->actions.size())
                : 0);
    }
    if (g_strcmp0(interface, "org.a11y.atspi.Text") == 0) {
        const std::optional<BusNode> node = node_at(*core, path);
        if (!node.has_value()) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                        "unknown object");
            return nullptr;
        }
        if (g_strcmp0(property, "CharacterCount") == 0) {
            return g_variant_new_int32(utf8_length(node->text_value));
        }
        if (g_strcmp0(property, "CaretOffset") == 0) {
            return g_variant_new_int32(
                utf8_cp_of(node->text_value, node->caret_byte));
        }
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                    "unknown Text property");
        return nullptr;
    }
    if (g_strcmp0(interface, "org.a11y.atspi.Value") == 0) {
        const std::optional<BusNode> node = node_at(*core, path);
        if (!node.has_value()) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                        "unknown object");
            return nullptr;
        }
        const BusNode& served = *node;
        if (g_strcmp0(property, "MinimumValue") == 0) {
            return g_variant_new_double(
                served.has_range ? served.range.minimum : 0.0);
        }
        if (g_strcmp0(property, "MaximumValue") == 0) {
            return g_variant_new_double(
                served.has_range ? served.range.maximum : 0.0);
        }
        if (g_strcmp0(property, "MinimumIncrement") == 0) {
            return g_variant_new_double(
                served.has_range ? served.range.step : 0.0);
        }
        if (g_strcmp0(property, "CurrentValue") == 0) {
            return g_variant_new_double(served.value);
        }
        if (g_strcmp0(property, "Text") == 0) {
            return g_variant_new_string(served.text_value.c_str());
        }
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                    "unknown Value property");
        return nullptr;
    }
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "unknown interface");
    return nullptr;
}

gboolean set_property_dispatcher(GDBusConnection*, const gchar*,
                                 const gchar* path, const gchar* interface,
                                 const gchar* property, GVariant* value,
                                 GError** error, gpointer user_data) {
    auto* core = static_cast<AdapterCore*>(user_data);
    // The registry's Id assignment on the application root is the one
    // writable property of this provider; bus-initiated value writes are
    // the Increment/Decrement actions' business, not a property's.
    if (g_strcmp0(interface, "org.a11y.atspi.Application") == 0 &&
        g_strcmp0(property, "Id") == 0 && is_root_path(*core, path)) {
        std::lock_guard<std::mutex> guard(core->lock);
        core->app_id = g_variant_get_int32(value);
        return TRUE;
    }
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                "property is not writable");
    return FALSE;
}

constexpr GDBusInterfaceVTable kAccessibleVTable{
    method_dispatcher, property_dispatcher, set_property_dispatcher};

} // namespace

const GDBusInterfaceVTable* accessible_vtable() {
    return &kAccessibleVTable;
}

std::uint32_t atspi_role_of(const SemanticNode& node) {
    switch (node.role) {
    case SemanticRole::Text:
        return static_cast<std::uint32_t>(AtspiRole::Label);
    case SemanticRole::Button:
        return static_cast<std::uint32_t>(AtspiRole::Button);
    case SemanticRole::Toggle:
        return static_cast<std::uint32_t>(AtspiRole::ToggleButton);
    case SemanticRole::Slider:
        return static_cast<std::uint32_t>(AtspiRole::Slider);
    case SemanticRole::TextField:
        return node.states.has(SemanticState::Sensitive)
                   ? static_cast<std::uint32_t>(AtspiRole::PasswordText)
                   : static_cast<std::uint32_t>(AtspiRole::Entry);
    case SemanticRole::Image:
        return static_cast<std::uint32_t>(AtspiRole::Image);
    case SemanticRole::Separator:
        return static_cast<std::uint32_t>(AtspiRole::Separator);
    case SemanticRole::ScrollArea:
        return static_cast<std::uint32_t>(AtspiRole::ScrollPane);
    case SemanticRole::Menu:
        return static_cast<std::uint32_t>(AtspiRole::Menu);
    case SemanticRole::MenuItem:
        return static_cast<std::uint32_t>(AtspiRole::MenuItem);
    case SemanticRole::Generic:
        // A plain container with children is a grouping; a leaf without
        // further meaning is a filler.
        return node.states.has(SemanticState::Focusable)
                   ? static_cast<std::uint32_t>(AtspiRole::Grouping)
                   : static_cast<std::uint32_t>(AtspiRole::Filler);
    }
    return static_cast<std::uint32_t>(AtspiRole::Invalid);
}

std::vector<std::uint32_t> atspi_states_of(const SemanticNode& node) {
    std::vector<std::uint32_t> states;
    const auto push = [&states](AtspiState state) {
        states.push_back(static_cast<std::uint32_t>(state));
    };
    // A served node exists in the committed tree and is on-screen; the
    // toolkit's presentation authority owns that fact.
    push(AtspiState::Visible);
    push(AtspiState::Showing);
    if (!node.states.has(SemanticState::Disabled)) {
        push(AtspiState::Enabled);
        push(AtspiState::Sensitive);
    }
    if (node.states.has(SemanticState::Focusable)) {
        push(AtspiState::Focusable);
    }
    if (node.states.has(SemanticState::Focused)) {
        push(AtspiState::Focused);
        push(AtspiState::Active);
    }
    if (node.states.has(SemanticState::Editable)) {
        push(AtspiState::Editable);
    }
    if (node.states.has(SemanticState::Selected)) {
        push(AtspiState::Selected);
    }
    if (node.states.has(SemanticState::Checked)) {
        push(AtspiState::Checked);
    }
    if (node.states.has(SemanticState::Expanded)) {
        push(AtspiState::Expandable);
        push(AtspiState::Expanded);
    }
    return states;
}

std::vector<std::pair<std::string, SemanticActionId>> atspi_actions_of(
    const SemanticNode& node) {
    // The protocol names of the typed actions this phase supports; text
    // editing serves through the EditableText methods, not the list.
    std::vector<std::pair<std::string, SemanticActionId>> named;
    for (const SemanticActionId action : node.actions) {
        switch (action) {
        case SemanticActionId::Activate:
            named.emplace_back("activate", action);
            break;
        case SemanticActionId::Focus:
            named.emplace_back("focus", action);
            break;
        case SemanticActionId::Increment:
            named.emplace_back("increment", action);
            break;
        case SemanticActionId::Decrement:
            named.emplace_back("decrement", action);
            break;
        case SemanticActionId::SetText:
        case SemanticActionId::InsertText:
        case SemanticActionId::DeleteText:
        case SemanticActionId::MoveCaret:
            break;
        }
    }
    return named;
}


const GDBusInterfaceInfo* find_interface(const std::string& name) {
    // The embedded official introspection parses once per process.
    static GDBusNodeInfo* introspection = []() -> GDBusNodeInfo* {
        GError* error = nullptr;
        GDBusNodeInfo* parsed = g_dbus_node_info_new_for_xml(
            fluido_linux_atspi_interfaces_xml, &error);
        if (parsed == nullptr && error != nullptr) {
            g_error_free(error);
        }
        return parsed;
    }();
    if (introspection == nullptr) {
        return nullptr;
    }
    return g_dbus_node_info_lookup_interface(introspection,
                                             name.c_str());
}

} // namespace fluido::linux_host::atspi
