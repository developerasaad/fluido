// Port of pages/selection.rs.

#include "pages.hpp"

#include <fluido/widgets/slider.hpp>
#include <fluido/widgets/tab_bar.hpp>

namespace fluido::showcase {

namespace {

const TabItem TABS[] = {
    {Icon::Home, "Home"},  {Icon::Grid, "New"},     {Icon::Wifi, "Radio"},
    {Icon::Music, "Library"}, {Icon::Search, "Search"},
};
constexpr std::size_t TAB_COUNT = sizeof(TABS) / sizeof(TABS[0]);

}  // namespace

void show_selection(PagesState::Selection& state, Marks& marks, Ui& ui) {
    page_section(ui, "Segmented controls", [&](Ui& s) {
        hint(s, "Click a segment, or drag the selection. It lifts into a lens on the way.");
        const Response library = s.segmented(&state.library, {"For You", "Library"});
        marks.set("segmented control", library.rect);
        s.segmented(&state.period, {"Day", "Week", "Month", "Year"});
        Segmented filter(&state.filter, {"All", "Invitations", "Photos", "Files", "Links"});
        filter.fit();
        s.add(filter);
    });

    page_section(ui, "Tab bar", [&](Ui& s) {
        hint(s, "Drag across the bar. The selection lifts into a clear blob that stands out "
                "from it.");
        const Rect space = s.allocate(vec2(s.available_width(), 96.0f));
        const Vec2 center = vec2(space.min.x + 230.0f, space.center().y);
        if (s.clip.contains(center)) {
            const std::vector<TabItem> tabs(TABS, TABS + TAB_COUNT);
            TabBar(&state.tab, tabs).show_at(*s.ctx, Id::make("demo tab bar"), center);
            marks.set("tab bar", Rect::from_center_size(center, vec2(400.0f, 62.0f)));
        }
    });

    page_section(ui, "On a glass panel", [&](Ui& s) {
        hint(s, "Controls take their colors from the glass below them.");
        const Material material = s.ctx->theme.thick;
        s.glass_panel(material, [&](Ui& panel) {
            panel.segmented(&state.on_glass_period, {"Day", "Week", "Month", "Year"});
            Slider level(&state.on_glass_level, 0.0f, 1.0f);
            panel.add(level);
            panel.toggle(&state.on_glass_switch, "Switch on glass");
        });
    });
}

}  // namespace fluido::showcase
