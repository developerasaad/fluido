// Port of pages/controls.rs.

#include "pages.hpp"

#include <fluido/widgets/controls.hpp>
#include <fluido/widgets/list.hpp>
#include <fluido/widgets/slider.hpp>

namespace fluido::showcase {

namespace {

/// A slider with a fixed width label before it.
Response labeled_slider(
    Ui& ui, const std::string& label, Slider&& slider) {
    return ui.horizontal([&](Ui& row) {
        Response out;
        row.vertical(110.0f, [&](Ui& column) { column.label(label); });
        out = row.add(slider);
        return out;
    });
}

}  // namespace

void show_controls(PagesState::Controls& state, Marks& marks, Ui& ui) {
    page_section(ui, "Sliders", [&](Ui& s) {
        hint(s, "While you drag, the thumb lifts into a clear lens and stretches with the "
                "motion.");
        const float width = std::clamp(ui.available_width() - 200.0f, 160.0f, 360.0f);
        Slider volume(&state.volume, 0.0f, 1.0f);
        volume.set_width(width);
        const Response volume_response = labeled_slider(s, "Volume", std::move(volume));
        marks.set("volume slider", volume_response.rect);
        Slider brightness(&state.brightness, 0.0f, 1.0f);
        brightness.set_width(width).set_tint(Color::ORANGE());
        labeled_slider(s, "Brightness", std::move(brightness));
        Slider rating(&state.rating, 0.0f, 8.0f);
        rating.set_step(1.0f).set_width(width).set_tint(Color::PURPLE());
        labeled_slider(s, "Rating: " + std::to_string(static_cast<int>(state.rating)),
                       std::move(rating));
        Slider zoom(&state.zoom, 0.0f, 1.0f);
        zoom.set_scale(1.8f).set_width(width).set_tint(Color::PINK());
        labeled_slider(s, "Large", std::move(zoom));
    });

    page_section(ui, "Switches", [&](Ui& s) {
        hint(s, "Click or drag the thumb.");
        Toggle wifi(state.wifi);
        wifi.set_label("Wi-Fi");
        const Response wifi_response = s.add(wifi);
        marks.set("wifi switch", wifi_response.rect);
        Toggle bluetooth(state.bluetooth);
        bluetooth.set_label("Bluetooth").set_tint(Color::BLUE());
        s.add(bluetooth);
        Toggle low_power(state.low_power);
        low_power.set_label("Low Power Mode").set_tint(Color::ORANGE());
        s.add(low_power);
        Toggle large(state.large_switch);
        large.set_label("Large").set_scale(1.6f);
        s.add(large);
    });

    page_section(ui, "Numbers", [&](Ui& s) {
        SettingsRow copies("Copies");
        copies.show(s, [&](Ui& row) {
            row.label(std::to_string(state.copies));
            Stepper stepper(&state.copies, 1, 10);
            row.add(stepper);
        });
        s.separator();
        SettingsRow line_height("Line height (drag sideways)");
        line_height.show(s, [&](Ui& row) {
            DragValue drag(&state.line_height);
            drag.set_speed(0.5f).set_range(0.0f, 100.0f).set_suffix(" pt");
            row.add(drag);
        });
    });
}

}  // namespace fluido::showcase
