// Port of pages/windows.rs.

#include "pages.hpp"

#include <fluido/widgets/button.hpp>
#include <fluido/widgets/dialog.hpp>
#include <fluido/widgets/slider.hpp>
#include <fluido/widgets/window.hpp>

namespace fluido::showcase {

void show_windows(PagesState::Windows& state, Marks& marks, Ui& ui) {
    page_section(ui, "Windows and sheets", [&](Ui& s) {
        hint(
            s, "Drag a window by its title. Double click the title to fold it. Click a window "
               "to raise it.");
        s.horizontal([&](Ui& row) {
            if (row.button("Inspector").clicked) {
                state.inspector_open = !state.inspector_open;
            }
            if (row.button("Palette").clicked) {
                state.palette_open = !state.palette_open;
            }
            Button sheet("Open Sheet");
            sheet.prominent();
            const Response sheet_response = row.add(sheet);
            marks.set("sheet button", sheet_response.rect);
            if (sheet_response.clicked) {
                state.sheet_open = true;
            }
        });
    });
}

/// Windows and the sheet. They float above the page, so they are drawn
/// outside its scroll area.
void windows_overlays(PagesState::Windows& state, Context& ctx, const Rect& area, bool visible) {
    if (visible) {
        Window inspector("Inspector");
        inspector.set_pos(vec2(area.min.x + 40.0f, 250.0f))
            .set_width(300.0f)
            .set_open(&state.inspector_open);
        inspector.show(ctx, [&](Ui& ui) {
            ui.label("Opacity");
            Slider opacity(&state.opacity, 0.0f, 1.0f);
            ui.add(opacity);
            ui.toggle(&state.snap, "Snap to grid");
            ui.segmented(&state.period, {"Day", "Week", "Month"});
            ui.horizontal([](Ui& actions) {
                actions.button("Cancel");
                actions.prominent_button("Apply");
            });
        });
        Window palette("Palette");
        palette.set_pos(vec2(area.min.x + 380.0f, 290.0f))
            .set_width(260.0f)
            .set_open(&state.palette_open);
        palette.show(ctx, [&](Ui& ui) {
            ui.grid(4, 10.0f, [&](Ui& cell, std::size_t i) {
                const Color colors[] = {
                    Color::RED(), Color::ORANGE(), Color::GREEN(), Color::BLUE()};
                const Color color = colors[i];
                Button drop = Button::icon_only(Icon::Drop);
                drop.tinted(color).set_width(cell.available_width());
                cell.add(drop);
            });
            ui.label("Windows bend the light of the windows below them.");
            ui.progress(state.progress);
        });
    }
    const float width = std::min(520.0f, ctx.screen.width() - 28.0f);
    sheet(ctx, Id::make("sheet"), &state.sheet_open, width, 330.0f, [&](Ui& ui) {
        ui.subheading("Sheet");
        ui.secondary("Drag it down by the handle, or click outside, to close it.");
        Slider volume(&state.sheet_volume, 0.0f, 1.0f);
        ui.add(volume);
        ui.toggle(&state.sheet_notifications, "Notifications");
    });
}

}  // namespace fluido::showcase
