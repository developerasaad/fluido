// Port of pages/settings.rs.

#include "pages.hpp"

#include <fluido/widgets/controls.hpp>
#include <fluido/widgets/list.hpp>
#include <fluido/widgets/slider.hpp>

namespace fluido::showcase {

void show_settings(PagesState::Settings& state, Ui& ui) {
    page_section(ui, "General", [&](Ui& s) {
        s.spacing = 4.0f;
        SettingsRow airplane("Airplane Mode");
        airplane.set_icon(Icon::Plane, Color::ORANGE());
        airplane.show(s, [&](Ui& row) {
            Toggle mode(state.airplane_mode);
            row.add(mode);
        });
        s.separator();
        SettingsRow wifi("Wi-Fi");
        wifi.set_icon(Icon::Wifi, Color::BLUE());
        wifi.show(s, [&](Ui& row) {
            Toggle on(state.wifi);
            row.add(on);
        });
        s.separator();
        SettingsRow bluetooth("Bluetooth");
        bluetooth.set_icon(Icon::Bluetooth, Color::BLUE());
        bluetooth.show(s, [&](Ui& row) {
            Toggle on(state.bluetooth);
            row.add(on);
        });
        s.separator();
        SettingsRow volume("Volume");
        volume.set_icon(Icon::Volume, Color::PINK());
        volume.show(s, [&](Ui& row) {
            Slider slider(&state.volume, 0.0f, 1.0f);
            slider.set_width(180.0f).set_tint(Color::PINK());
            row.add(slider);
        });
        s.separator();
        SettingsRow text_size("Text Size");
        text_size.set_icon(Icon::Sun, Color::INDIGO());
        text_size.show(s, [&](Ui& row) {
            Stepper stepper(&state.text_size, 0, 10);
            row.add(stepper);
        });
    });

    // These rows change the real theme of the showcase.
    Theme theme = ui.ctx->theme;
    page_section(ui, "Accessibility", [&](Ui& s) {
        s.spacing = 4.0f;
        SettingsRow transparency("Reduce Transparency");
        transparency.set_icon(Icon::Eye, Color::BLUE());
        transparency.show(s, [&](Ui& row) {
            Toggle on(theme.reduce_transparency);
            row.add(on);
        });
        s.separator();
        SettingsRow motion("Reduce Motion");
        motion.set_icon(Icon::Flash, Color::GREEN());
        motion.show(s, [&](Ui& row) {
            Toggle on(theme.reduce_motion);
            row.add(on);
        });
        s.separator();
        SettingsRow contrast("Increase Contrast");
        contrast.set_icon(Icon::Moon, Color::gray(0.35f));
        contrast.show(s, [&](Ui& row) {
            Toggle on(theme.increase_contrast);
            row.add(on);
        });
        s.separator();
        SettingsRow adapt("Adapt Glass to Background");
        adapt.set_icon(Icon::Drop, Color::TEAL());
        adapt.show(s, [&](Ui& row) {
            Toggle on(theme.adaptive);
            row.add(on);
        });
    });
    ui.ctx->theme = theme;
}

}  // namespace fluido::showcase
