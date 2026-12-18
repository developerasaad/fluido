// Port of widgets/menu.rs: menus, menu buttons, combo boxes and context
// menus.

#pragma once

#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/icon.hpp>
#include <fluido/material.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/popup.hpp>

#include <cstddef>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

namespace fluido {

/// Row inside a menu.
class MenuItem : public Widget {
  public:
    /// Creates a menu item.
    explicit MenuItem(std::string_view label);

    /// Shows `icon` before the label.
    MenuItem& set_icon(Icon icon);
    /// Shows a keyboard shortcut at the end, such as `Ctrl N`. It is only a
    /// label.
    MenuItem& set_shortcut(std::string_view shortcut);
    /// Shows a check mark when `checked`.
    MenuItem& set_checked(bool checked);
    /// Shows the item in red, for actions that delete something.
    MenuItem& destructive();

    Response ui(Ui& ui) override;

  private:
    std::string_view label_;
    std::optional<Icon> icon_;
    std::string_view shortcut_;
    bool checked_ = false;
    bool destructive_ = false;
};

/// A button that opens a menu. Its glass grows into the menu, and the menu
/// flows back into the button when it closes.
class MenuButton {
  public:
    /// Creates a menu button. Leave `label` empty for an icon only button.
    explicit MenuButton(std::string_view label);

    /// Shows `icon` before the label.
    MenuButton& set_icon(Icon icon);
    /// Shows an up and down chevron at the end, as on a combo box.
    MenuButton& chevron();
    /// Sets the width of the menu. The default is 230.
    MenuButton& set_menu_width(float width);
    /// Makes the button at least `width` points wide. Its label then starts
    /// at the left.
    MenuButton& set_min_width(float width);

    /// Shows the button, and the menu items drawn by `f` while it is open.
    /// Close the menu with `Context::set_popup` on the returned id when an
    /// item is clicked.
    Response show(Ui& ui, const std::function<void(Ui&)>& f);

  private:
    std::string_view label_;
    std::optional<Icon> icon_;
    bool chevron_ = false;
    float width_ = 230.0f;
    float min_width_ = 0.0f;
};

/// A button that shows the selected option and opens a menu of all options.
class ComboBox {
  public:
    /// Creates a combo box that sets `selected` to the index of the chosen
    /// option.
    ComboBox(std::size_t* selected, const std::vector<std::string_view>& options);

    /// Sets the width of the button and its menu. The default is 180.
    ComboBox& set_width(float width);

    /// Shows the combo box. Returns `true` when the selection changed.
    bool show(Ui& ui);

  private:
    std::size_t* selected_;
    const std::vector<std::string_view>& options_;
    float width_ = 180.0f;
};

/// Menu on secondary click, forming at the pointer.
template <typename F>
void context_menu(Context& ctx, const Response& target, float width, F&& f) {
    const Id id = target.id.with("ctx");
    if (target.secondary_clicked) {
        const Vec2 p = ctx.pointer_or(target.rect.center());
        ctx.set(id, p);
        ctx.set_popup(id, true);
    }
    const Vec2 at = ctx.get<Vec2>(id);
    popup(ctx, id, Rect::from_center_size(at, Vec2::splat(18.0f)), width, f);
}

}  // namespace fluido
