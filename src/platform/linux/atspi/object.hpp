// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux/atspi header: the immutable served table of the
// adapter and the GDBus serving of one node. The table is rebuilt from
// every committed snapshot (publish()) and swapped atomically; the bus
// workers resolve a node's data through a shared_ptr copy under a short
// lock and never block the UI thread. object.cpp holds the interface
// vtables; adapter.cpp drives the lifecycle.

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <fluido/accessibility/semantics.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>

#include "adapter.hpp"

typedef struct _GDBusConnection GDBusConnection;
typedef struct _GDBusMethodInvocation GDBusMethodInvocation;
typedef struct _GVariant GVariant;
typedef struct _GDBusInterfaceInfo GDBusInterfaceInfo;
typedef struct _GDBusInterfaceVTable GDBusInterfaceVTable;

namespace fluido::linux_host::atspi {

// The AT-SPI2 role and state enum values of the pinned protocol
// (atspi-constants.h of at-spi2-core 2.58.0, verified at the phase
// research gate; the historical Fluido port's wrong values are not
// repeated). Only the entries this toolkit maps are named.
enum class AtspiRole : std::uint32_t {
    Invalid = 0,
    Filler = 20,
    CheckBox = 7,
    Label = 29,
    Image = 27,
    Menu = 33,
    MenuItem = 35,
    PageTabList = 38,
    Panel = 39,
    PasswordText = 40,
    Button = 43,
    ScrollPane = 49,
    Separator = 50,
    Slider = 51,
    Text = 61,
    ToggleButton = 62,
    Application = 75,
    Entry = 79,
    Grouping = 99,
};

enum class AtspiState : std::uint32_t {
    Invalid = 0,
    Active = 1,
    Checked = 4,
    Editable = 7,
    Enabled = 8,
    Expandable = 9,
    Expanded = 10,
    Focusable = 11,
    Focused = 12,
    Selected = 23,
    Sensitive = 24,
    Showing = 25,
    Visible = 30,
};

// One served node of the committed table (a plain value copy of the
// semantic entry plus the bus identity).
struct BusNode {
    std::string path;
    SurfaceId surface{};
    SemanticId id{};
    // The parent path; the surface roots' parent is the application root.
    std::string parent_path;
    std::vector<std::string> children;
    std::int32_t index_in_parent = 0;

    std::string name;
    std::string description;
    std::uint32_t role = 0;
    std::vector<std::uint32_t> states;
    // Presentation bounds in surface-logical coordinates.
    Rect bounds{};

    bool has_value = false;
    double value = 0.0;
    bool has_range = false;
    SemanticRange range{};

    // The supported actions: (protocol name, the typed action) pairs.
    std::vector<std::pair<std::string, SemanticActionId>> actions;

    bool serves_text = false;
    bool serves_editable_text = false;
    bool sensitive = false; // privacy: value content never leaves
    // The served text (masked for sensitive targets).
    std::string text_value;
    // Caret and selection byte offsets of the committed text.
    std::uint32_t caret_byte = 0;
    std::uint32_t selection_start_byte = 0;
    std::uint32_t selection_end_byte = 0;
};

// The immutable table of one publish generation: every served node keyed
// by its bus path, plus the surface subtree roots in order.
struct BusTable {
    std::vector<std::string> surface_roots; // paths under the app root
    std::unordered_map<std::string, BusNode> nodes;
};

// The serving context shared by the adapter (owner thread) and the bus
// workers: the committed table, the action routing and the registration
// constants. Every handler copies what it needs under the lock and
// answers without holding it.
struct AdapterCore {
    std::mutex lock;
    std::shared_ptr<const BusTable> table;
    AtspiAdapter::ActionDispatch dispatch;
    AtspiAdapter::Options options;
    std::string root_path;
    std::string unique_name;
    std::string bus_address;
    std::int32_t app_id = 0;
};

// The role/state/text mappings of the semantic model onto the pinned
// protocol enums (the toolkit owns its vocabulary; the adapter maps).
[[nodiscard]] std::uint32_t atspi_role_of(const SemanticNode& node);
[[nodiscard]] std::vector<std::uint32_t> atspi_states_of(
    const SemanticNode& node);
[[nodiscard]] std::vector<std::pair<std::string, SemanticActionId>>
atspi_actions_of(const SemanticNode& node);

// The unified interface vtable object.cpp serves: one dispatcher routes
// every interface by its name; the adapter registers it for each
// interface one node serves.
[[nodiscard]] const GDBusInterfaceVTable* accessible_vtable();

// The parsed interface info of one protocol interface name (the embedded
// official introspection; null on a parse failure or unknown name).
[[nodiscard]] const GDBusInterfaceInfo* find_interface(
    const std::string& name);

} // namespace fluido::linux_host::atspi
