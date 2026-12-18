// Port of pages/lists.rs.

#include "pages.hpp"

#include <fluido/widgets/drag_drop.hpp>

#include <cstdio>

namespace fluido::showcase {

namespace {

const std::tuple<const char*, Color, Color> TILES[] = {
    {"Coast", Color::TEAL(), Color::BLUE()},
    {"Dune", Color::ORANGE(), Color::PINK()},
    {"Moss", Color::GREEN(), Color::TEAL()},
    {"Dusk", Color::INDIGO(), Color::PINK()},
    {"Ember", Color::RED(), Color::ORANGE()},
    {"Lagoon", Color::BLUE(), Color::GREEN()},
    {"Iris", Color::PURPLE(), Color::INDIGO()},
    {"Citrus", Color::YELLOW(), Color::GREEN()},
};
constexpr std::size_t TILE_COUNT = sizeof(TILES) / sizeof(TILES[0]);

constexpr float TASK_HEIGHT = 40.0f;

/// A task card with a grip at its end.
void task_row(Ui& ui, const std::string& task, float width) {
    const Rect rect = ui.allocate(vec2(width, TASK_HEIGHT));
    const Color fill = ui.surface.fill_color();
    const Color text = ui.surface.text_color();
    const Color grip = ui.surface.tertiary_color();
    auto label = ui.layout_text(task, TextStyle::make(15.0f));
    Painter painter = ui.painter();
    painter.fill(rect, 12.0f, fill);
    for (int k = 0; k < 3; ++k) {
        const float y = rect.center().y - 5.0f + 5.0f * static_cast<float>(k);
        painter.line(vec2(rect.max.x - 30.0f, y), vec2(rect.max.x - 16.0f, y), 1.6f, grip);
    }
    painter.text(
        vec2(rect.min.x + 14.0f, rect.center().y - label->size.y * 0.5f), label, text);
    if (Node* node = ui.access(ui.make_id("task", std::string_view(task)), Role::Label, rect)) {
        node->set_label(task);
    }
}

}  // namespace

void show_lists(PagesState::Lists& state, Marks& marks, Ui& ui) {
    page_section(ui, "Horizontal", [&](Ui& s) {
        hint(s, "Swipe sideways, or hold Shift while turning the wheel.");
        ScrollArea tiles = ScrollArea::horizontal();
        tiles.set_id("tiles").set_height(140.0f).set_fade_sides(28.0f, 28.0f);
        tiles.show(s, [&](Ui& row) {
            for (std::size_t i = 0; i < 24; ++i) {
                const auto& [name, top, bottom] = TILES[i % TILE_COUNT];
                const Rect rect = row.allocate(vec2(170.0f, 118.0f));
                const TextStyle style =
                    TextStyle::make(15.0f).with_weight(Weight::Semibold);
                auto label =
                    row.layout_text(std::string(name) + " " + std::to_string(i + 1), style);
                Painter painter = row.painter();
                painter.shadow(
                    rect.translate(vec2(0.0f, 4.0f)), 22.0f, 14.0f, Color::black(0.18f));
                painter.gradient(rect, 22.0f, top, bottom, vec2(0.6f, 1.0f));
                painter.text(
                    rect.min + vec2(16.0f, rect.height() - 16.0f - label->size.y), label,
                    Color::WHITE());
            }
        });
    });

    page_section(ui, "Both directions", [&](Ui& s) {
        ScrollArea sheet = ScrollArea::both();
        sheet.set_id("sheet").set_height(200.0f).set_content_width(1290.0f);
        sheet.show(s, [&](Ui& content) {
            content.spacing = 0.0f;
            for (std::size_t row_index = 0; row_index < 40; ++row_index) {
                content.horizontal([&](Ui& row) {
                    row.spacing = 0.0f;
                    for (std::size_t column = 0; column < 15; ++column) {
                        const Rect rect = row.allocate(vec2(86.0f, 30.0f));
                        const std::string name =
                            std::string(1, static_cast<char>('A' + column))
                            + std::to_string(row_index + 1);
                        auto label = row.layout_text(name, TextStyle::make(13.0f));
                        const Color text = row.surface.secondary_color();
                        const Color line = row.surface.separator_color();
                        Painter painter = row.painter();
                        painter.fill(
                            Rect{vec2(rect.max.x - 1.0f, rect.min.y), rect.max}, 0.0f, line);
                        painter.fill(
                            Rect{vec2(rect.min.x, rect.max.y - 1.0f), rect.max}, 0.0f, line);
                        painter.text(rect.center() - label->size * 0.5f, label, text);
                    }
                });
            }
        });
    });

    page_section(ui, "100 000 rows", [&](Ui& s) {
        hint(s, "Only the rows in view are laid out, so a long list costs as much as a short "
                "one.");
        const Rect rect = s.scope([&](Ui& inner) {
            ScrollArea list;
            list.set_id("long").set_height(220.0f);
            list.show_rows(
                inner, 32.0f, 100000,
                [&](Ui& rows, std::pair<std::size_t, std::size_t> range) {
                    for (std::size_t i = range.first; i < range.second; ++i) {
                        const float width = rows.available_width() - 12.0f;
                        const Rect rect = rows.allocate(vec2(width, 32.0f));
                        const Color fill = rows.surface.fill_color();
                        const Color text = rows.surface.text_color();
                        const Color secondary = rows.surface.secondary_color();
                        auto title = rows.layout_text(
                            "Row " + std::to_string(i + 1),
                            TextStyle::make(14.0f).with_weight(Weight::Medium));
                        char code[16];
                        std::snprintf(
                            code, sizeof(code), "#%05llX",
                            static_cast<unsigned long long>((i * 7919) % 0xFFFFF));
                        auto code_layout = rows.layout_text(code, TextStyle::make(13.0f));
                        Painter painter = rows.painter();
                        if (i % 2 == 0) {
                            painter.fill(rect, 9.0f, fill);
                        }
                        painter.text(
                            vec2(
                                rect.min.x + 12.0f,
                                rect.center().y - title->size.y * 0.5f),
                            title, text);
                        const Vec2 right = vec2(
                            rect.max.x - 12.0f - code_layout->size.x,
                            rect.center().y - code_layout->size.y * 0.5f);
                        painter.text(right, code_layout, secondary);
                    }
                });
        });
        marks.set("long list", rect);
    });

    page_section(ui, "Reorder", [&](Ui& s) {
        hint(s, "Drag a task to a new place. Escape puts it back.");
        s.spacing = 6.0f;
        const Rect rect = s.scope([&](Ui& inner) {
            reorder(inner, Id::make("tasks"), state.tasks, [&](Ui& task_ui, std::string& task) {
                const float width = task_ui.available_width();
                task_row(task_ui, task, width);
            });
        });
        marks.set("task list", rect);
    });

    page_section(ui, "Drag between lists", [&](Ui& s) {
        const float width = std::max((s.available_width() - 16.0f) * 0.5f, 120.0f);
        std::optional<std::tuple<std::size_t, std::size_t, std::size_t>> moved;
        s.horizontal([&](Ui& row) {
            for (std::size_t board = 0; board < 2; ++board) {
                const char* name = board == 0 ? "To do" : "Done";
                row.vertical(width, [&](Ui& column) {
                    column.strong(name);
                    const std::vector<std::string>& items = state.boards[board];
                    auto [dropped, rect] = column.scope([&](Ui& zone) {
                        return drop_zone<std::pair<std::size_t, std::size_t>>(
                            zone, Id::make("board", static_cast<std::uint64_t>(board)),
                            vec2(width, 150.0f),
                            [&](Ui& list) {
                                list.spacing = 6.0f;
                                for (std::size_t i = 0; i < items.size(); ++i) {
                                    const std::string& task = items[i];
                                    // The same id in both lists, so a card
                                    // lands where it is let go.
                                    const Id id = Id::make("card", std::string_view(task));
                                    drag_source_id(
                                        list, id, std::make_pair(board, i),
                                        [&task, width](Ui& card) {
                                            task_row(card, task, width);
                                        });
                                }
                            });
                    });
                    marks.set(board == 0 ? "todo list" : "done list", rect);
                    if (dropped && dropped->first != board) {
                        moved = std::make_tuple(dropped->first, dropped->second, board);
                    }
                });
            }
        });
        if (moved) {
            const auto [from, i, to] = *moved;
            std::string task = state.boards[from][i];
            state.boards[from].erase(
                state.boards[from].begin() + static_cast<std::ptrdiff_t>(i));
            state.boards[to].push_back(std::move(task));
        }
    });
}

}  // namespace fluido::showcase
