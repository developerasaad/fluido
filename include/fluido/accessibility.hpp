// Accessibility tree for screen readers and other assistive technology.
//
// Widgets describe themselves with `Ui::access` while they are drawn.
// Nothing is collected until a screen reader asks for the tree, so an app
// without one pays nothing. The window host passes the tree to the platform
// through the native adapters (UIA, AT-SPI, NSAccessibility) and turns
// requests from the screen reader into `Event::Access` input.

#pragma once

#include <optional>
#include <string>
#include <vector>

#include <fluido/geometry.hpp>
#include <fluido/id.hpp>

namespace fluido {

/// What kind of element a node is. Screen readers announce it with the label.
enum class Role {
    Button,
    Link,
    CheckBox,
    Switch,
    RadioButton,
    Slider,
    SpinButton,
    TextInput,
    MultilineTextInput,
    PasswordInput,
    SearchInput,
    Label,
    Heading,
    Tab,
    TabList,
    MenuItem,
    ComboBox,
    ProgressIndicator,
    Meter,
    Image,
    ColorWell,
    ScrollView,
    List,
    ListItem,
    Group,
};

/// Returns `true` for roles that react to a click.
constexpr bool role_clickable(Role role) {
    switch (role) {
        case Role::Button:
        case Role::Link:
        case Role::CheckBox:
        case Role::Switch:
        case Role::RadioButton:
        case Role::Tab:
        case Role::MenuItem:
        case Role::ComboBox:
        case Role::ColorWell:
            return true;
        default:
            return false;
    }
}

/// Returns `true` for the text input roles. (Internal.)
constexpr bool role_text_input(Role role) {
    return role == Role::TextInput || role == Role::MultilineTextInput
        || role == Role::PasswordInput || role == Role::SearchInput;
}

/// The number of a slider, stepper or progress indicator.
struct Numeric {
    /// Current value.
    double value = 0.0;
    /// Smallest value.
    double min = 0.0;
    /// Largest value.
    double max = 0.0;
    /// Step between values, if it moves in steps.
    std::optional<double> step;
};

/// One element as assistive technology sees it.
struct Node {
    /// The id of the widget. Requests from the screen reader carry it.
    Id id;
    /// What kind of element it is.
    Role role = Role::Group;
    /// Bounds in points.
    Rect rect;
    /// The name read out first.
    std::string label;
    /// Text content or a value, read out after the label.
    std::optional<std::string> value;
    /// The number of a slider or stepper.
    std::optional<Numeric> numeric;
    /// Whether a checkbox or switch is on.
    std::optional<bool> toggled;
    /// Whether a tab, segment or menu item is selected.
    std::optional<bool> selected;
    /// Whether a menu or section is open.
    std::optional<bool> expanded;
    /// The element cannot be used right now.
    bool disabled = false;
    /// Set when the node was registered with `Context::focusable`.
    bool focusable = false;
    /// (Internal) the layer the widget was drawn on.
    std::size_t layer = 0;

    /// Creates a node without a label.
    Node() = default;
    Node(const Id& id_, Role role_, const Rect& rect_)
        : id(id_), role(role_), rect(rect_) {}

    // Fluent setters, the C++ spelling of the upstream builder methods
    // (`n.label("...").toggled(on)`); the fields above keep the upstream
    // names, so the setters take a set_ prefix.
    Node& set_label(std::string text) & {
        label = std::move(text);
        return *this;
    }
    Node& set_value(std::string text) & {
        value = std::move(text);
        return *this;
    }
    Node& set_numeric(double v, double min, double max, std::optional<double> step) & {
        numeric = Numeric{v, min, max, step};
        return *this;
    }
    Node& set_toggled(bool on) & {
        toggled = on;
        return *this;
    }
    Node& set_selected(bool on) & {
        selected = on;
        return *this;
    }
    Node& set_expanded(bool on) & {
        expanded = on;
        return *this;
    }
    Node&& set_label(std::string text) && { return std::move(set_label(std::move(text))); }
    Node&& set_value(std::string text) && { return std::move(set_value(std::move(text))); }
    Node&& set_numeric(double v, double min, double max, std::optional<double> step) && {
        return std::move(set_numeric(v, min, max, step));
    }
    Node&& set_toggled(bool on) && { return std::move(set_toggled(on)); }
    Node&& set_selected(bool on) && { return std::move(set_selected(on)); }
    Node&& set_expanded(bool on) && { return std::move(set_expanded(on)); }
};

/// A request from assistive technology. Arrives as `Event::Access` and is
/// applied by the widget it targets.
struct Action {
    enum class Kind {
        /// Press the element.
        Click,
        /// Give the element keyboard focus.
        Focus,
        /// Take keyboard focus away from the element.
        Blur,
        /// One step up. Delivered to the focused widget as the right arrow key.
        Increment,
        /// One step down. Delivered as the left arrow key.
        Decrement,
        /// Replace the whole text of a field.
        SetValue,
        /// Set the value of a slider or stepper.
        SetNumber,
        /// Insert text at the caret, replacing the selection.
        ReplaceSelection,
    };

    Kind kind = Kind::Click;
    /// Text for `SetValue` and `ReplaceSelection`.
    std::string text;
    /// Number for `SetNumber`.
    double number = 0.0;

    static Action click() { return Action{Kind::Click, "", 0.0}; }
    static Action focus() { return Action{Kind::Focus, "", 0.0}; }
    static Action blur() { return Action{Kind::Blur, "", 0.0}; }
    static Action increment() { return Action{Kind::Increment, "", 0.0}; }
    static Action decrement() { return Action{Kind::Decrement, "", 0.0}; }
    static Action set_value(std::string text) { return Action{Kind::SetValue, std::move(text), 0.0}; }
    static Action set_number(double v) { return Action{Kind::SetNumber, "", v}; }
    static Action replace_selection(std::string text) {
        return Action{Kind::ReplaceSelection, std::move(text), 0.0};
    }

    friend bool operator==(const Action& a, const Action& b) {
        return a.kind == b.kind && a.text == b.text && a.number == b.number;
    }
};

/// The kind of a layer group node, from the order of the layer it wraps.
/// Maps to the platform window, dialog, alert and tooltip roles.
enum class AccessGroup {
    Window,
    Dialog,
    Alert,
    Tooltip,
    Group,
};

/// A node of the built tree, as the platform adapters see it. Bounds are in
/// points; `pixels_per_point` on the tree scales them to pixels.
struct AccessNode {
    /// The id of the widget. Requests from the screen reader carry it.
    Id id;
    /// What kind of element it is.
    Role role = Role::Group;
    /// For layer group nodes (and the root): what the layer was.
    AccessGroup group = AccessGroup::Group;
    /// Bounds in points.
    Rect rect;
    /// The name read out first.
    std::string label;
    /// Text content or a value, read out after the label. For a plain
    /// label the value carries the text.
    std::string value;
    /// The number of a slider or stepper.
    std::optional<Numeric> numeric;
    /// Whether a checkbox or switch is on.
    std::optional<bool> toggled;
    /// Whether a tab, segment or menu item is selected.
    std::optional<bool> selected;
    /// Whether a menu or section is open.
    std::optional<bool> expanded;
    /// The element cannot be used right now.
    bool disabled = false;
    /// The actions the adapter should offer.
    bool action_click = false;
    bool action_focus = false;
    bool action_increment = false;
    bool action_set_value = false;
    bool action_replace_selection = false;
    /// Children, in drawing order.
    std::vector<Id> children;
};

/// The whole tree of one frame, the input of the native adapters. Built by
/// `Context::access_update`; a window host passes it to the platform and
/// turns requests into `Event::Access`.
struct AccessTree {
    /// Title of the window, the label of the root.
    std::string title;
    /// The root node, which is the window itself. Its id is `root_id()`.
    Id root;
    /// Bounds of the window in points.
    Rect screen;
    /// Points to pixels, applied to every bound.
    float pixels_per_point = 1.0f;
    /// The node with keyboard focus, or the root.
    Id focus;
    /// Every node, including layer groups and the root. Children of a node
    /// come after it in the order they were pushed.
    std::vector<AccessNode> nodes;

    /// Finds the node with `id`, or null.
    const AccessNode* find(const Id& id) const {
        for (const AccessNode& n : nodes) {
            if (n.id == id) {
                return &n;
            }
        }
        return nullptr;
    }
};

/// The id of the root node of `AccessTree`.
constexpr Id root_id() {
    return Id(0x9e37'79b9'7f4a'7c15ULL);
}
}  // namespace fluido
