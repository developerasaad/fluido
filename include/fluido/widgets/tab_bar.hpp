// Port of widgets/tab_bar.rs: the floating tab bar. While the selection is
// dragged it lifts into a clear blob that stands out from the bar.

#pragma once

#include <fluido/accessibility.hpp>
#include <fluido/animation.hpp>
#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/icon.hpp>
#include <fluido/input.hpp>
#include <fluido/material.hpp>
#include <fluido/paint.hpp>
#include <fluido/text.hpp>
#include <fluido/theme.hpp>
#include <fluido/widgets/thumb.hpp>

#include <vector>

namespace fluido {

/// One tab of a tab bar: the icon above the label.
struct TabItem {
    Icon icon;
    std::string_view label;
};

/// A floating glass tab bar. While the selection is dragged it lifts into a
/// clear blob that stands out from the bar.
class TabBar {
  public:
    /// Creates a tab bar with an icon and a label per tab.
    TabBar(std::size_t* selected, const std::vector<TabItem>& tabs)
        : selected_(selected), tabs_(tabs) {}

    /// Shows the bar centered on `center`, above the content. Returns `true`
    /// when the selection changed.
    bool show_at(Context& ctx, const Id& id, const Vec2& center) &&;

  private:
    std::size_t* selected_;
    const std::vector<TabItem>& tabs_;
};

}  // namespace fluido
