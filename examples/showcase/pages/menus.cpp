// Port of pages/menus.rs.

#include "pages.hpp"

#include <fluido/widgets/button.hpp>
#include <fluido/widgets/menu.hpp>

#include <cstdio>

namespace fluido::showcase {

void show_menus(PagesState::Menus& state, Marks& marks, Ui& ui) {
    page_section(ui, "Menus", [&](Ui& s) {
        hint(s, "The button turns into the menu. Press, slide to an item and release to pick "
                "it.");
        s.horizontal([&](Ui& row) {
            bool close = false;
            MenuButton options("Options");
            options.set_icon(Icon::Sliders);
            const Response options_response = options.show(row, [&](Ui& menu) {
                MenuItem new_folder("New Folder");
                new_folder.set_icon(Icon::Folder).set_shortcut("Ctrl N");
                close |= menu.add(new_folder).clicked;
                MenuItem duplicate("Duplicate");
                duplicate.set_icon(Icon::Copy).set_shortcut("Ctrl D");
                close |= menu.add(duplicate).clicked;
                MenuItem share("Share");
                share.set_icon(Icon::Share);
                close |= menu.add(share).clicked;
                menu.separator();
                const std::pair<bool, const char*> sorts[] = {
                    {false, "Sort by Name"}, {true, "Sort by Date"}};
                for (const auto& [by_date, name] : sorts) {
                    MenuItem item(name);
                    item.set_checked(state.sort_by_date == by_date);
                    if (menu.add(item).clicked) {
                        state.sort_by_date = by_date;
                        close = true;
                    }
                }
                menu.separator();
                MenuItem remove("Delete");
                remove.set_icon(Icon::Trash).destructive();
                close |= menu.add(remove).clicked;
            });
            marks.set("options menu", options_response.rect);
            if (close) {
                row.ctx->set_popup(options_response.id, false);
            }

            bool more_close = false;
            MenuButton more("");
            more.set_icon(Icon::Ellipsis).set_menu_width(180.0f);
            const Response more_response = more.show(row, [&](Ui& menu) {
                const std::pair<Icon, const char*> entries[] = {
                    {Icon::Heart, "Favorite"},
                    {Icon::Download, "Download"},
                    {Icon::Link, "Copy Link"}};
                for (const auto& [icon, name] : entries) {
                    MenuItem item(name);
                    item.set_icon(icon);
                    more_close |= menu.add(item).clicked;
                }
            });
            if (more_close) {
                row.ctx->set_popup(more_response.id, false);
            }
        });
    });

    page_section(ui, "Combo box", [&](Ui& s) {
        ComboBox size(&state.size, {"Small", "Medium", "Large", "Extra Large"});
        size.set_width(190.0f);
        size.show(s);
    });

    page_section(ui, "Color picker", [&](Ui& s) {
        s.horizontal([&](Ui& row) {
            row.color_picker(&state.color);
            char hex[16];
            std::snprintf(hex, sizeof(hex), "#%06X", state.color.to_hex());
            row.label(hex);
            Button tinted("Tinted with it");
            row.add(tinted.tinted(state.color));
        });
    });

    page_section(ui, "Context menu", [&](Ui& s) {
        hint(s, "Right click the card.");
        const Rect rect = s.allocate(vec2(std::min(s.available_width(), 420.0f), 120.0f));
        const Id id = s.make_id("context menu card");
        const Response response = s.interact(id, rect, Sense::Click);
        const auto [hue, sat, val] = state.color.to_hsv();
        (void)sat;
        (void)val;

        const Color other = Color::from_hsv(hue + 0.12f, 0.7f, 0.9f);
        s.painter().gradient(rect, 22.0f, state.color, other, vec2(0.7f, 0.7f));
        context_menu(*s.ctx, response, 200.0f, [&](Ui& menu) {
            MenuItem open("Open");
            open.set_icon(Icon::Window);
            menu.add(open);
            MenuItem rename("Rename");
            rename.set_icon(Icon::Pencil);
            menu.add(rename);
            MenuItem trash("Move to Trash");
            trash.set_icon(Icon::Trash).destructive();
            menu.add(trash);
        });
    });
}

}  // namespace fluido::showcase
