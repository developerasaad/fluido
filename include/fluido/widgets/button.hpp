// Port of widgets/button.hpp: buttons, button groups, split buttons and
// links.

#pragma once

#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/icon.hpp>
#include <fluido/material.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/press.hpp>

#include <vector>

namespace fluido {

/// The surface of a button.
enum class ButtonKind {
    /// Regular glass.
    Glass,
    /// Glass in the accent color, for the main action.
    Prominent,
    /// Clear glass, for buttons over photos and video.
    Clear,
    /// No surface until hovered, with the label in the accent color.
    Plain,
};

/// The size of a button.
enum class ButtonSize {
    /// 80 percent of the control height.
    Small,
    /// The control height of the theme.
    Regular,
    /// 136 percent of the control height.
    Large,
};

/// A button with a label, an icon or both. It swells and stretches towards
/// the pointer while pressed.
class Button : public Widget {
  public:
    /// Creates a glass button with a text label.
    explicit Button(std::string_view label);
    /// Round button with only an icon.
    static Button icon_only(Icon icon);

    /// Shows `icon` before the label.
    Button& set_icon(Icon icon);
    /// Sets the kind of surface.
    Button& set_kind(ButtonKind kind);
    /// Uses the accent color, for the main action.
    Button& prominent();
    /// Uses clear glass, for buttons over photos and video.
    Button& clear();
    /// Shows only the label, in the accent color, until hovered.
    Button& plain();
    /// Uses glass tinted with `color`.
    Button& tinted(Color color);
    /// Sets the size.
    Button& set_size(ButtonSize size);
    /// Uses the small size.
    Button& small();
    /// Uses the large size.
    Button& large();
    /// Sets the corners. The default is a capsule.
    Button& set_corner(const Corner& corner);
    /// Makes the button at least `width` points wide.
    Button& set_min_width(float width);
    /// Makes the button exactly `width` points wide.
    Button& set_width(float width);
    /// Draw as switched on.
    Button& set_selected(bool on);
    /// Gives the button an id of its own, for buttons that move in the
    /// layout.
    Button& set_id(Id id);

    Response ui(Ui& ui) override;

  private:
    std::tuple<float, float, float, float> metrics(const Context& ctx) const;

    std::string_view label_;
    std::optional<Icon> icon_;
    ButtonKind kind_ = ButtonKind::Glass;
    /// Color when `tinted` was used (upstream `ButtonKind::Tinted(Color)`).
    std::optional<Color> tint_;
    ButtonSize size_ = ButtonSize::Regular;
    Corner corner_ = Corner::capsule();
    float min_width_ = 0.0f;
    std::optional<float> width_;
    bool selected_ = false;
    std::optional<Id> id_;
};

/// Colored glass: denser and less blurred through than the neutral
/// material.
Material button_tinted(Material m, Color c);

/// A row of icon buttons on one piece of glass.
class ButtonGroup {
  public:
    /// Icon and tooltip per button.
    explicit ButtonGroup(const std::vector<std::pair<Icon, std::string_view>>& items);

    /// Returns the clicked index.
    std::optional<std::size_t> show(Ui& ui) const;

  private:
    const std::vector<std::pair<Icon, std::string_view>>* items_;
};

/// A floating action button that splits into several when pressed. The
/// pieces are one fused glass surface, so they part and merge like drops.
class SplitButton {
  public:
    /// Creates a button showing `icon` that splits into one tinted drop
    /// per item.
    SplitButton(Icon icon, const std::vector<std::pair<Icon, Color>>& items);

    /// Shows the button and returns the index of the item that was clicked.
    std::optional<std::size_t> show(Ui& ui) const;

  private:
    Icon icon_;
    const std::vector<std::pair<Icon, Color>>* items_;
};

}  // namespace fluido
