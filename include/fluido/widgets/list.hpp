// Port of widgets/list.rs: navigation list, settings rows, sections and
// tables.

#pragma once

#include <fluido/accessibility.hpp>
#include <fluido/animation.hpp>
#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/icon.hpp>
#include <fluido/material.hpp>
#include <fluido/text.hpp>
#include <fluido/theme.hpp>
#include <fluido/ui.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fluido {

/// One row of a navigation list: the icon shown before the label.
struct NavItem {
    Icon icon;
    std::string_view label;
};

/// Vertical navigation list with a sliding highlight. Returns `true` on
/// change.
///
/// A row is selected as soon as the button goes down, as in a sidebar on
/// macOS, and the frame runs again before it is shown, so content drawn
/// before the list already shows the new selection.
bool nav_list(Ui& ui, std::size_t* selected, const std::vector<NavItem>& items);

/// Groups the widgets added in `f` on a card that starts with `title`.
///
/// The title is inside the card, so it stays readable over any wallpaper.
template <typename F>
auto section(Ui& ui, std::string_view title, F&& f) {
    return ui.card([&, title](Ui& sub) {
        const TextStyle style =
            TextStyle::make(sub.ctx->theme.body_size + 1.0f).with_weight(Weight::Semibold);
        const Color color = sub.surface.text_color();
        sub.styled_text(title, style, color);
        f(sub);
    });
}

/// A table with a header row. Columns share the width equally.
void table(
    Ui& ui,
    const std::vector<std::string_view>& header,
    const std::vector<std::vector<std::string>>& rows);

/// A row of a settings list: an optional colored icon, a title, and controls
/// at the trailing end. Screen readers name the trailing controls after the
/// title.
class SettingsRow {
  public:
    /// Creates a row with a title.
    explicit SettingsRow(std::string_view title)
        : title_(title) {}

    /// Shows `icon` in white on a rounded square of `color` before the
    /// title.
    SettingsRow& set_icon(Icon icon, Color color) {
        icon_ = std::make_pair(icon, color);
        return *this;
    }

    /// Shows the row. `trailing` draws the controls at its end.
    template <typename F>
    void show(Ui& ui, F&& trailing) {
        const float w = ui.available_width();
        const Rect r = ui.allocate(vec2(w, 40.0f));
        const TextStyle st = TextStyle::make(ui.ctx->theme.body_size);
        auto l = ui.layout_text(title_, st);
        const Color c = ui.surface.text_color();
        float x = r.min.x;
        Painter p = ui.painter();
        if (icon_) {
            const Rect b = Rect::from_center_size(
                vec2(x + 14.0f, r.center().y), Vec2::splat(28.0f));
            p.gradient(
                b, 8.0f, icon_->second.lerp(Color::WHITE(), 0.14f), icon_->second,
                vec2(0.0f, 1.0f));
            p.icon(b.center(), 17.0f, icon_->first, Color::WHITE());
            x += 40.0f;
        }
        p.text(vec2(x, r.center().y - l->size.y * 0.5f), l, c);
        const float left = x + l->size.x + 16.0f;
        const Id id = ui.next_id();
        if (Node* n = ui.access(id.with("title"), Role::Label, r)) {
            n->set_label(std::string(title_));
        }
        // Right aligned by remembering last frame's width.
        const std::optional<Width> prev = ui.ctx->try_get<Width>(id);
        if (!prev) {
            ui.ctx->request_relayout();
        }
        const float tw = prev ? prev->v : 0.0f;
        const Rect tr{vec2(std::max(r.max.x - tw, left), r.min.y), r.max};
        const std::size_t from = ui.ctx->access_nodes().size();
        const auto [out, used] = ui.row_sized(id, tr, trailing);
        ui.ctx->access_label_since(from, title_);
        ui.ctx->set(id, Width{used.x});
    }

  private:
    /// Width of the trailing controls of last frame.
    struct Width {
        float v = 0.0f;
    };

    std::optional<std::pair<Icon, Color>> icon_;
    std::string_view title_;
};

}  // namespace fluido
