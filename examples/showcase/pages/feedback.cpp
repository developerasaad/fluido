// Port of pages/feedback.rs.

#include "pages.hpp"

#include <fluido/widgets/button.hpp>
#include <fluido/widgets/collapsing.hpp>
#include <fluido/widgets/controls.hpp>
#include <fluido/widgets/dialog.hpp>
#include <fluido/widgets/progress.hpp>

#include <cstdio>

namespace fluido::showcase {

void show_feedback(PagesState::Feedback& state, Marks& marks, Ui& ui) {
    page_section(ui, "Checkboxes and radio buttons", [&](Ui& s) {
        s.horizontal([&](Ui& row) {
            row.checkbox(&state.notify, "Notifications");
            row.checkbox(&state.sounds, "Sounds");
            row.checkbox(&state.badges, "Badges");
        });
        s.horizontal([&](Ui& row) {
            const char* names[] = {"Automatic", "High", "Low"};
            for (std::size_t i = 0; i < 3; ++i) {
                row.radio(&state.quality, i, names[i]);
            }
        });
    });

    page_section(ui, "Progress", [&](Ui& s) {
        s.progress(state.progress);
        s.horizontal([&](Ui& row) {
            char done[16];
            std::snprintf(done, sizeof(done), "%.0f%%", state.progress * 100.0f);
            Gauge progress(state.progress, done);
            progress.set_size(76.0f);
            row.add(progress);
            Gauge battery(state.battery, "Battery");
            battery.set_size(76.0f).set_tint(Color::ORANGE());
            row.add(battery);
            Gauge disk(state.storage, "Disk");
            disk.set_size(76.0f).set_tint(Color::BLUE());
            row.add(disk);
            row.spinner();
            if (row.button("Change values").clicked) {
                state.progress = std::fmod(state.progress + 0.37f, 1.0f);
                state.battery = std::fmod(state.battery + 0.53f, 1.0f);
                state.storage = std::fmod(state.storage + 0.29f, 1.0f);
            }
        });
    });

    page_section(ui, "Toasts and alerts", [&](Ui& s) {
        s.horizontal([&](Ui& row) {
            Button toast("Show Toast");
            toast.set_icon(Icon::Bell);
            const Response toast_response = row.add(toast);
            marks.set("toast button", toast_response.rect);
            if (toast_response.clicked) {
                row.ctx->toast(Icon::Check, "Saved to Library");
            }
            Button alert_button("Show Alert");
            alert_button.set_icon(Icon::Warning);
            const Response alert_response = row.add(alert_button);
            marks.set("alert button", alert_response.rect);
            if (alert_response.clicked) {
                state.alert_open = true;
            }
        });
    });

    page_section(ui, "Collapsing sections", [&](Ui& s) {
        collapsing(s, "Playback", [&](Ui& body) {
            body.label("The content unfolds on a spring and fades in as it opens.");
            body.checkbox(&state.autoplay, "Play the next song");
        });
        collapsing(s, "About", [](Ui& body) { body.secondary("Fluido showcase"); });
    });

    page_section(ui, "Table", [&](Ui& s) {
        hint(s, "What one glass element costs on the GPU.");
        table(
            s, {"Layer", "Source", "Samples per pixel"},
            {
                {"Lens", "Backdrop", "1 to 16"},
                {"Blur", "Mip chain", "8"},
                {"Rim", "Distance field", "0"},
            });
    });

    const std::vector<std::string_view> buttons{"Cancel", "Delete"};
    const Id id = Id::make("delete album alert");
    if (alert(*ui.ctx, id, &state.alert_open, "Delete Album?",
              "The photos stay in your library.", buttons)
        == std::optional<std::size_t>(1)) {
        ui.ctx->toast(Icon::Trash, "Album deleted");
    }
}

}  // namespace fluido::showcase
