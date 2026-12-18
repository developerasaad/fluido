// The pages of the showcase. Each translation unit draws one page and owns
// its state. Port of examples/showcase/src/pages/mod.rs.

#pragma once

#include <fluido/animation.hpp>
#include <fluido/app.hpp>
#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/icon.hpp>
#include <fluido/material.hpp>
#include <fluido/theme.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/list.hpp>
#include <fluido/widgets/panel.hpp>
#include <fluido/widgets/scroll.hpp>

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fluido::showcase {

class Showcase;

/// A page of the showcase, in sidebar order.
enum class Page {
    Player,
    Buttons,
    Controls,
    Selection,
    Text,
    Menus,
    Feedback,
    Windows,
    Lists,
    Settings,
    Lab,
};

/// Icon and title of every page, for the sidebar.
struct NavEntry {
    Icon icon;
    const char* title;
};

const std::array<NavEntry, 11>& page_navigation();
const char* page_title(Page page);
/// Every page, in sidebar order.
const std::array<Page, 11>& page_all();

/// Rectangles of widgets that the capture code presses and drags.
class Marks {
  public:
    void set(const char* name, const Rect& rect);
    /// Rectangle of a marked widget. Aborts if the widget was never drawn.
    Rect rect(const char* name) const;

  private:
    std::unordered_map<std::string, Rect> marks_;
};

/// The pages of the showcase, each with its own state. Port of the
/// per-module `State` structs.
struct PagesState {
    std::optional<Page> shown;
    /// Runs from 0 to 1 while a page appears.
    Spring appear = Spring::make(1.0f);
    Marks marks;

    // player.rs
    struct Player {
        bool playing = true;
        /// Position in the song, 0 to 1.
        float position = 0.34f;
        std::size_t tab = 0;
        /// The album shown in the detail view, if one is open.
        std::optional<std::size_t> album;
        /// Runs from 0 to 1 while the list or the detail view appears.
        Spring appear = Spring::make(1.0f);
    };
    // buttons.rs
    struct Buttons {
        bool liked = true;
    };
    // controls.rs
    struct Controls {
        float volume = 0.6f;
        float brightness = 0.35f;
        float rating = 3.0f;
        float zoom = 0.5f;
        bool wifi = true;
        bool bluetooth = false;
        bool low_power = true;
        bool large_switch = true;
        int copies = 3;
        float line_height = 42.0f;
    };
    // selection.rs
    struct Selection {
        std::size_t library = 0;
        std::size_t period = 0;
        std::size_t filter = 0;
        std::size_t tab = 0;
        std::size_t on_glass_period = 0;
        float on_glass_level = 0.0f;
        bool on_glass_switch = false;
    };
    // text.rs
    struct Text {
        std::string query;
        std::string name = "Liquid";
        std::string password = "glasshouse";
        std::string notes =
            "Fields of several lines wrap and scroll.\nSelect with the mouse or Shift and the "
            "arrow keys.";
    };
    // menus.rs
    struct Menus {
        bool sort_by_date = false;
        std::size_t size = 1;
        Color color = Color::INDIGO();
    };
    // feedback.rs
    struct Feedback {
        bool notify = true;
        bool sounds = false;
        bool badges = true;
        std::size_t quality = 0;
        float progress = 0.62f;
        float battery = 0.8f;
        float storage = 0.35f;
        bool alert_open = false;
        bool autoplay = true;
    };
    // windows.rs
    struct Windows {
        bool inspector_open = true;
        bool palette_open = true;
        bool sheet_open = false;
        float opacity = 0.5f;
        bool snap = true;
        std::size_t period = 1;
        float progress = 0.6f;
        float sheet_volume = 0.4f;
        bool sheet_notifications = true;
    };
    // lists.rs
    struct Lists {
        std::vector<std::string> tasks{
            "Pick up the glass", "Sand the edges", "Polish", "Mount the frame", "Hang it"};
        /// Two lists, "To do" and "Done", that items move between.
        std::array<std::vector<std::string>, 2> boards{
            std::vector<std::string>{
                "Write the release notes", "Record the clips", "Test on Linux"},
            std::vector<std::string>{"Accessibility tree"}};
    };
    // settings.rs
    struct Settings {
        bool airplane_mode = false;
        bool wifi = true;
        bool bluetooth = true;
        float volume = 0.6f;
        int text_size = 3;
    };
    // lab.rs
    struct Lab {
        Material material = Material::CLEAR;
        /// Center of the lens.
        Vec2 position = vec2(620.0f, 190.0f);
        /// Height of the lens. It is 1.7 times as wide.
        float size = 170.0f;
    };

    Player player;
    Buttons buttons;
    Controls controls;
    Selection selection;
    Text text;
    Menus menus;
    Feedback feedback;
    Windows windows;
    Lists lists;
    Settings settings;
    Lab lab;
};

// ----- page entry points (one per upstream module) -----

void show_player(PagesState::Player& state, Marks& marks, const std::vector<ImageId>& covers,
                 Context& ctx, const Rect& area);
void show_buttons(PagesState::Buttons& state, Marks& marks, Ui& ui);
void show_controls(PagesState::Controls& state, Marks& marks, Ui& ui);
void show_selection(PagesState::Selection& state, Marks& marks, Ui& ui);
void show_text(PagesState::Text& state, Ui& ui);
void show_menus(PagesState::Menus& state, Marks& marks, Ui& ui);
void show_feedback(PagesState::Feedback& state, Marks& marks, Ui& ui);
void show_windows(PagesState::Windows& state, Marks& marks, Ui& ui);
void show_lists(PagesState::Lists& state, Marks& marks, Ui& ui);
void show_settings(PagesState::Settings& state, Ui& ui);
void show_lab(PagesState::Lab& state, Context& ctx, const FrameInfo& info, const Rect& area);
void windows_overlays(PagesState::Windows& state, Context& ctx, const Rect& area, bool visible);

// ----- shared pieces of mod.rs -----

/// Draws the current page into `area`, the window right of the sidebar.
void show_page(Showcase& app, Context& ctx, const FrameInfo& info, const Rect& area);

/// A page that is a title and a column of sections.
void scrolling_page(PagesState& state, Context& ctx, const Rect& area, Page page);

/// The page title, on a soft shade so it reads over any wallpaper.
void page_title(Ui& ui, std::string_view title);

/// A short explanation under a section title.
void hint(Ui& ui, std::string_view text);

/// A titled card, like `fluido::section`, that comes into focus while its
/// page appears. The page sets the opacity of the `Ui` as it appears, and
/// the blur follows it. The blur of a page's content when it starts to
/// appear, in points: 8.
template <typename F>
void page_section(Ui& ui, std::string_view title, F&& f) {
    const float appear = ui.opacity;
    const Rect rect = ui.scope([&](Ui& sub) {
        ::fluido::section(sub, title, [&f](Ui& inner) { f(inner); });
    });
    ui.painter().blur(rect, 20.0f, 8.0f * (1.0f - appear));
}

}  // namespace fluido::showcase
