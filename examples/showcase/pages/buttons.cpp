// Port of pages/buttons.rs.

#include "pages.hpp"
#include "showcase.hpp"

#include <fluido/widgets/button.hpp>

namespace fluido::showcase {

void show_buttons(PagesState::Buttons& state, Marks& marks, Ui& ui) {
    page_section(ui, "Styles", [&](Ui& s) {
        hint(s, "Glass buttons swell and stretch towards the pointer while pressed.");
        s.horizontal([&](Ui& row) {
            Button regular("Regular");
            regular.set_icon(Icon::Drop);
            const Response regular_response = row.add(regular);
            marks.set("regular button", regular_response.rect);
            Button prominent("Prominent");
            row.add(prominent.prominent());
            Button clear("Clear");
            row.add(clear.clear());
            Button plain("Plain");
            row.add(plain.plain());
            row.add_enabled(false, [](Ui& disabled) {
                Button off("Disabled");
                return disabled.add(off);
            });
        });
    });

    page_section(ui, "Sizes", [&](Ui& s) {
        s.horizontal([&](Ui& row) {
            Button small("Small");
            row.add(small.small());
            Button regular("Regular");
            row.add(regular);
            Button large("Large");
            large.set_icon(Icon::Star);
            row.add(large.large());
        });
    });

    page_section(ui, "Tinted", [&](Ui& s) {
        s.horizontal([&](Ui& row) {
            const std::pair<const char*, Color> colors[] = {
                {"Red", Color::RED()},
                {"Orange", Color::ORANGE()},
                {"Green", Color::GREEN()},
                {"Teal", Color::TEAL()},
                {"Indigo", Color::INDIGO()},
                {"Pink", Color::PINK()},
            };
            for (const auto& [name, color] : colors) {
                Button tinted(name);
                row.add(tinted.tinted(color));
            }
        });
    });

    page_section(ui, "Icon buttons", [&](Ui& s) {
        hint(s, "Hover a button to see its name. The heart stays on when clicked.");
        s.horizontal([&](Ui& row) {
            for (const Icon icon : {Icon::Plus, Icon::Search, Icon::Share, Icon::Trash}) {
                Button button = Button::icon_only(icon);
                row.add(button).on_hover_text(row, icon_name(icon));
            }
            Button phone = Button::icon_only(Icon::Phone);
            phone.large().tinted(Color::GREEN());
            row.add(phone);
            Button heart = Button::icon_only(Icon::Heart);
            heart.large().set_selected(state.liked);
            if (row.add(heart).clicked) {
                state.liked = !state.liked;
            }
        });
    });

    page_section(ui, "Button groups", [&](Ui& s) {
        hint(s, "Related actions share one piece of glass.");
        s.horizontal([&](Ui& row) {
            const std::vector<std::pair<Icon, std::string_view>> back_forward{
                {Icon::ChevronLeft, "Back"}, {Icon::ChevronRight, "Forward"}};
            ButtonGroup(back_forward).show(row);
            const std::vector<std::pair<Icon, std::string_view>> actions{
                {Icon::Share, "Share"},
                {Icon::Copy, "Copy"},
                {Icon::Pencil, "Edit"},
                {Icon::Ellipsis, "More"}};
            ButtonGroup(actions).show(row);
        });
    });

    page_section(ui, "Split button", [&](Ui& s) {
        hint(s, "Press the plus. It splits into drops that pull apart and fuse again when it "
                "closes.");
        const std::vector<std::pair<Icon, Color>> items{
            {Icon::Camera, Color::ORANGE()},
            {Icon::Photo, Color::GREEN()},
            {Icon::Music, Color::PINK()},
            {Icon::Mail, Color::BLUE()}};
        auto [picked, rect] = s.scope([&](Ui& inner) {
            return SplitButton(Icon::Plus, items).show(inner);
        });
        marks.set(
            "split button",
            Rect::from_min_size(rect.min, vec2(rect.height(), rect.height())));
        if (picked) {
            const char* names[] = {"Camera", "Photo", "Music", "Mail"};
            s.ctx->toast(Icon::Check, names[*picked]);
        }
    });

    page_section(ui, "Links", [&](Ui& s) {
        s.hyperlink("rust-glass on GitHub", "https://github.com/MasterKPG/rust-glass");
    });
}

}  // namespace fluido::showcase
