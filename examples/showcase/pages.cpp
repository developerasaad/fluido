// The pages of the showcase: the shared page chrome. Port of
// examples/showcase/src/pages/mod.rs.

#include "pages.hpp"

#include "showcase.hpp"

namespace fluido::showcase {

const std::array<NavEntry, 11>& page_navigation() {
    static const std::array<NavEntry, 11> navigation = {{
        {Icon::Music, "Player"},
        {Icon::Drop, "Buttons"},
        {Icon::Sliders, "Sliders & Switches"},
        {Icon::Layers, "Segments & Tabs"},
        {Icon::Keyboard, "Text Fields"},
        {Icon::Ellipsis, "Menus & Pickers"},
        {Icon::Bell, "Feedback"},
        {Icon::Window, "Windows & Sheets"},
        {Icon::Grid, "Lists & Drag"},
        {Icon::Gear, "Settings"},
        {Icon::Palette, "Material Lab"},
    }};
    return navigation;
}

const char* page_title(Page page) {
    return page_navigation()[static_cast<std::size_t>(page)].title;
}

const std::array<Page, 11>& page_all() {
    static const std::array<Page, 11> all = {{
        Page::Player,
        Page::Buttons,
        Page::Controls,
        Page::Selection,
        Page::Text,
        Page::Menus,
        Page::Feedback,
        Page::Windows,
        Page::Lists,
        Page::Settings,
        Page::Lab,
    }};
    return all;
}

void Marks::set(const char* name, const Rect& rect) {
    marks_[name] = rect;
}

Rect Marks::rect(const char* name) const {
    const auto it = marks_.find(name);
    if (it == marks_.end()) {
        std::fprintf(stderr, "nothing marked as %s\n", name);
        std::abort();
    }
    return it->second;
}

void show_page(Showcase& app, Context& ctx, const FrameInfo& info, const Rect& area) {
    PagesState& state = app.pages;
    switch (app.page) {
        case Page::Player:
            show_player(state.player, state.marks, app.covers, ctx, area);
            break;
        case Page::Lab:
            show_lab(state.lab, ctx, info, area);
            break;
        default:
            scrolling_page(state, ctx, area, app.page);
            break;
    }
    windows_overlays(state.windows, ctx, area, app.page == Page::Windows);
}

void scrolling_page(PagesState& state, Context& ctx, const Rect& area, Page page) {
    // A new page forms out of nothing: it slides up a little and fades in.
    if (state.shown != std::optional<Page>(page)) {
        state.shown = page;
        state.appear = Spring::make(0.0f);
    }
    const Tuning tuning = ctx.tuning(Tuning::make(0.42f, 1.0f));
    if (state.appear.step(1.0f, tuning, ctx.dt)) {
        ctx.request_repaint();
    }
    const float appear = state.appear.value;
    const Rect rect =
        Rect{area.min + vec2(14.0f, 0.0f), area.max - vec2(10.0f, 0.0f)}
            .translate(vec2(0.0f, 12.0f * (1.0f - appear)));
    Marks& marks = state.marks;
    region(
        ctx, Id::make("page", static_cast<std::uint64_t>(page)), rect, [&](Ui& ui) {
            ui.opacity = appear;
            ScrollArea scroll;
            scroll.set_fade(36.0f, 36.0f).set_insets(34.0f, 40.0f);
            scroll.show(ui, [&](Ui& content) {
                content.max_rect.max.x -= 18.0f;
                content.spacing = 14.0f;
                page_title(content, page_title(page));
                switch (page) {
                    case Page::Buttons:
                        show_buttons(state.buttons, marks, content);
                        break;
                    case Page::Controls:
                        show_controls(state.controls, marks, content);
                        break;
                    case Page::Selection:
                        show_selection(state.selection, marks, content);
                        break;
                    case Page::Text:
                        show_text(state.text, content);
                        break;
                    case Page::Menus:
                        show_menus(state.menus, marks, content);
                        break;
                    case Page::Feedback:
                        show_feedback(state.feedback, marks, content);
                        break;
                    case Page::Windows:
                        show_windows(state.windows, marks, content);
                        break;
                    case Page::Lists:
                        show_lists(state.lists, marks, content);
                        break;
                    case Page::Settings:
                        show_settings(state.settings, content);
                        break;
                    default:
                        break;
                }
            });
        });
}

void page_title(Ui& ui, std::string_view title) {
    const TextStyle style =
        TextStyle::make(ui.ctx->theme.title_size + 4.0f).with_weight(Weight::Bold);
    auto layout = ui.layout_text(title, style);
    const Rect rect = ui.allocate(layout->size);
    const bool dark = ui.surface.darkness() > 0.5f;
    const Color shade = dark ? Color::black(0.32f) : Color::white(0.55f);
    const Color color = ui.surface.text_color();
    Painter painter = ui.painter();
    painter.shadow(rect.expand2(vec2(10.0f, 2.0f)), 14.0f, 18.0f, shade);
    painter.text(rect.min, layout, color);
}

void hint(Ui& ui, std::string_view text) {
    const TextStyle style = TextStyle::make(ui.ctx->theme.body_size - 1.0f);
    const Color color = ui.surface.secondary_color();
    ui.styled_text(text, style, color);
}

}  // namespace fluido::showcase
