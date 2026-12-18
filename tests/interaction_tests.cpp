// Ports of the upstream interaction tests (tests/interaction.rs) that are
// not covered by the focused widget test files: buttons, menus, scrolling,
// dialogs, windows, the screen reader tree, drag and drop, reordering,
// text editing, IME and frame scheduling.

#include "test_harness.hpp"

#include "interaction_rig.hpp"

#include <fluido/ui.hpp>
#include <fluido/widgets/controls.hpp>
#include <fluido/widgets/dialog.hpp>
#include <fluido/widgets/drag_drop.hpp>
#include <fluido/widgets/list.hpp>
#include <fluido/widgets/menu.hpp>
#include <fluido/widgets/scroll.hpp>
#include <fluido/widgets/slider.hpp>
#include <fluido/widgets/tab_bar.hpp>
#include <fluido/widgets/text_edit.hpp>
#include <fluido/widgets/window.hpp>

#include <map>
#include <string>
#include <vector>

using namespace fluido;
using fluido::test::Rig;
using fluido::test::page;

FLUIDO_TEST(interaction, button_clicks_only_when_released_inside) {
    Rig rig;
    int n = 0;
    Rect r;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            const Response b = ui.button("Press");
            r = b.rect;
            n += b.clicked ? 1 : 0;
        });
    };
    rig.idle(2, ui);
    rig.click(vec2(60.0f, 60.0f), ui);
    rig.drag(vec2(60.0f, 60.0f), vec2(500.0f, 400.0f), ui);
    FLUIDO_EXPECT_EQ(n, 1);
    FLUIDO_EXPECT(r.width() > 40.0f);
}

FLUIDO_TEST(interaction, a_click_asks_for_the_next_frame) {
    // Content that changes on click without any animation still shows the
    // change at once, without waiting for the pointer to move.
    Rig rig;
    bool open = false;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            if (!open && ui.allocate_response(vec2(120.0f, 40.0f), Sense::Click).clicked) {
                open = true;
            }
        });
    };
    rig.idle(2, ui);
    rig.frame({Event::pointer_moved(vec2(100.0f, 70.0f))}, ui);
    rig.frame({Event::pointer_down()}, ui);
    rig.frame({Event::pointer_up()}, ui);
    FLUIDO_EXPECT(open);
    FLUIDO_EXPECT(rig.ctx.wants_repaint());
}

FLUIDO_TEST(interaction, disabled_button_does_nothing) {
    Rig rig;
    int n = 0;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            const Response r = ui.add_enabled(false, [](Ui& sub) { return sub.button("Press"); });
            n += r.clicked ? 1 : 0;
        });
    };
    rig.idle(2, ui);
    rig.click(vec2(60.0f, 60.0f), ui);
    FLUIDO_EXPECT_EQ(n, 0);
}

FLUIDO_TEST(interaction, tab_bar_follows_a_drag) {
    Rig rig;
    std::size_t sel = 0;
    const std::vector<TabItem> tabs{
        {Icon::Home, "A"}, {Icon::Star, "B"}, {Icon::Heart, "C"}, {Icon::Search, "D"}};
    const auto ui = [&](Context& ctx) {
        TabBar(&sel, tabs).show_at(ctx, Id::make("t"), vec2(400.0f, 500.0f));
    };
    rig.idle(3, ui);
    rig.drag(vec2(285.0f, 500.0f), vec2(285.0f + 77.0f * 2.0f, 500.0f), ui);
    FLUIDO_EXPECT_EQ(sel, std::size_t{2});
}

FLUIDO_TEST(interaction, typing_selecting_and_replacing) {
    Rig rig;
    std::string s;
    std::vector<HostCommand> copied;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            TextEdit field(&s);
            field.set_width(300.0f);
            ui.add(field);
        });
    };
    rig.idle(2, ui);
    rig.click(vec2(120.0f, 66.0f), ui);
    rig.frame({Event::text("Hello glass")}, ui);
    const Modifiers ctrl{false, true, false, true};
    rig.frame(
        {Event::modifiers(ctrl), Event::key(Key::Char('a')), Event::key(Key::Char('c'))}, ui);
    for (const HostCommand& c : rig.ctx.host_commands) {
        copied.push_back(c);
    }
    rig.ctx.host_commands.clear();
    rig.frame({Event::modifiers(Modifiers{}), Event::text("X")}, ui);
    rig.frame({Event::text("YZ")}, ui);
    rig.frame({Event::key(Key::Left()), Event::key(Key::Backspace())}, ui);
    FLUIDO_EXPECT(s == "XZ");
    bool saw_text = false;
    for (const HostCommand& c : copied) {
        if (c.text.find("Hello glass") != std::string::npos) {
            saw_text = true;
        }
    }
    FLUIDO_EXPECT(saw_text);
}

FLUIDO_TEST(interaction, menu_opens_picks_and_closes) {
    Rig rig;
    std::size_t sel = 0;
    const std::vector<std::string_view> options{"One", "Two", "Three"};
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            ComboBox combo(&sel, options);
            combo.set_width(160.0f);
            combo.show(ui);
        });
    };
    rig.idle(2, ui);
    rig.click(vec2(100.0f, 66.0f), ui);
    rig.idle(60, ui);
    // Second row of the open menu.
    rig.click(vec2(100.0f, 50.0f + 8.0f + 38.0f + 18.0f), ui);
    rig.idle(60, ui);
    // Closed again: this click must not pick anything.
    rig.click(vec2(100.0f, 50.0f + 8.0f + 76.0f + 18.0f), ui);
    rig.idle(30, ui);
    FLUIDO_EXPECT_EQ(sel, std::size_t{1});
}

FLUIDO_TEST(interaction, menu_closes_on_outside_press_and_escape) {
    Rig rig;
    bool open = false;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            const Response r = MenuButton("Menu").show(ui, [](Ui& sub) {
                MenuItem item("Item");
                sub.add(item);
            });
            open = ctx.popup_open(r.id);
        });
    };
    rig.idle(2, ui);
    rig.click(vec2(70.0f, 66.0f), ui);
    rig.idle(40, ui);
    rig.click(vec2(600.0f, 500.0f), ui);
    rig.idle(40, ui);
    rig.click(vec2(70.0f, 66.0f), ui);
    rig.idle(40, ui);
    rig.frame({Event::key(Key::Escape())}, ui);
    rig.idle(2, ui);
    FLUIDO_EXPECT(!open);
}

FLUIDO_TEST(interaction, scroll_moves_content_and_returns_from_the_end) {
    Rig rig;
    float y = 0.0f;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            ScrollArea area;
            area.set_height(200.0f);
            area.show(ui, [&](Ui& sub) {
                for (int i = 0; i < 30; ++i) {
                    const Response r = sub.label("Row " + std::to_string(i));
                    if (i == 0) {
                        y = r.rect.min.y;
                    }
                }
            });
        });
    };
    rig.idle(3, ui);
    rig.frame({Event::pointer_moved(vec2(100.0f, 120.0f))}, ui);
    rig.frame({Event::scroll(vec2(0.0f, -100.0f))}, ui);
    rig.idle(60, ui);
    FLUIDO_EXPECT_NEAR(y, 50.0f - 100.0f, 1.0);
    for (int i = 0; i < 10; ++i) {
        rig.frame({Event::scroll(vec2(0.0f, 500.0f))}, ui);
    }
    rig.idle(120, ui);
    FLUIDO_EXPECT_NEAR(y, 50.0f, 0.6);
}

FLUIDO_TEST(interaction, content_behind_a_modal_is_out_of_reach) {
    Rig rig;
    int n = 0;
    bool open = true;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) { n += ui.button("Behind").clicked ? 1 : 0; });
        alert(ctx, Id::make("a"), &open, "Title", "Message", {"Cancel", "OK"});
    };
    rig.idle(40, ui);
    rig.click(vec2(60.0f, 60.0f), ui);
    FLUIDO_EXPECT_EQ(n, 0);
}

FLUIDO_TEST(interaction, everything_comes_to_rest) {
    Rig rig;
    float v = 0.5f;
    bool on = false;
    std::size_t sel = 0;
    std::size_t tab = 0;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            ui.button("Press");
            ui.slider(&v, 0.0f, 1.0f);
            ui.toggle(&on, "Toggle");
            ui.segmented(&sel, {"A", "B"});
            ui.progress(0.4f);
        });
        const std::vector<TabItem> tabs{{Icon::Home, "A"}, {Icon::Star, "B"}};
        TabBar(&tab, tabs).show_at(ctx, Id::make("t"), vec2(400.0f, 560.0f));
    };
    rig.idle(2, ui);
    rig.drag(vec2(120.0f, 110.0f), vec2(300.0f, 110.0f), ui);
    rig.frame({Event::pointer_moved(vec2(790.0f, 10.0f))}, ui);
    rig.idle(240, ui);
    // An idle window must not keep drawing.
    FLUIDO_EXPECT(!rig.ctx.wants_repaint());
}

FLUIDO_TEST(interaction, window_folds_moves_and_closes) {
    Rig rig;
    bool open = true;
    const auto ui = [&](Context& ctx) {
        Window w("W");
        w.set_pos(vec2(100.0f, 100.0f)).set_width(240.0f).set_open(&open);
        w.show(ctx, [](Ui& ui) { ui.label("Body"); });
    };
    rig.idle(60, ui);
    rig.drag(vec2(220.0f, 120.0f), vec2(320.0f, 220.0f), ui);
    rig.idle(60, ui);
    // The close button moved along: 24 points in from the left edge.
    rig.click(vec2(224.0f, 223.0f), ui);
    FLUIDO_EXPECT(!open);
}

FLUIDO_TEST(interaction, screen_reader_sees_and_operates_widgets) {
    Rig rig;
    rig.ctx.set_accessibility(true);
    int n = 0;
    float v = 0.5f;
    bool on = false;
    std::string text;
    std::vector<Id> ids;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            const Response b = ui.button("Save");
            n += b.clicked ? 1 : 0;
            Slider slider(&v, 0.0f, 1.0f);
            slider.set_step(0.1f);
            const Response s = ui.add(slider);
            ctx.access_label(s.id, "Volume");
            const Response t = ui.toggle(&on, "Wi-Fi");
            const Response f = ui.text_edit(&text, "Name");
            ids = {b.id, s.id, t.id, f.id};
        });
    };
    rig.idle(2, ui);
    const std::vector<Node> nodes = rig.ctx.access_nodes();
    const auto find = [&](Role role) {
        for (const Node& node : nodes) {
            if (node.role == role) {
                return node;
            }
        }
        return Node{};
    };
    FLUIDO_EXPECT(find(Role::Button).label == "Save");
    FLUIDO_EXPECT(find(Role::Slider).label == "Volume");
    FLUIDO_EXPECT(find(Role::Switch).toggled == std::optional<bool>(false));
    FLUIDO_EXPECT(find(Role::TextInput).focusable);
    rig.frame({Event::access(ids[0], Action::click())}, ui);
    rig.frame({Event::access(ids[1], Action::increment())}, ui);
    rig.frame({Event::access(ids[2], Action::click())}, ui);
    rig.frame({Event::access(ids[3], Action::set_value("Ada"))}, ui);
    rig.idle(2, ui);
    const AccessTree tree = rig.ctx.access_update("Test");
    FLUIDO_EXPECT_EQ(n, 1);
    FLUIDO_EXPECT_NEAR(v, 0.6, 1e-5);
    FLUIDO_EXPECT(on);
    FLUIDO_EXPECT(text == "Ada");
    FLUIDO_EXPECT(tree.nodes.size() >= std::size_t{5});
}

FLUIDO_TEST(interaction, no_tree_is_built_without_a_screen_reader) {
    Rig rig;
    const auto ui = [&](Context& ctx) {
        page(ctx, [](Ui& ui) { ui.button("Save"); });
    };
    rig.idle(2, ui);
    FLUIDO_EXPECT(rig.ctx.access_nodes().empty());
}

FLUIDO_TEST(interaction, horizontal_scroll_takes_sideways_input_and_leaves_vertical_to_the_page) {
    Rig rig;
    float x = 0.0f;
    float y = 0.0f;
    const auto cards = [](Ui& ui, std::size_t n, float* first) {
        for (std::size_t i = 0; i < n; ++i) {
            const Response r = ui.button("Card " + std::to_string(i));
            if (i == 0) {
                *first = r.rect.min.x;
            }
        }
    };
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            ScrollArea area;
            area.set_height(300.0f);
            area.show(ui, [&](Ui& sub) {
                y = sub.label("Top").rect.min.y;
                ScrollArea row = ScrollArea::horizontal();
                row.set_id("row").set_height(60.0f);
                row.show(sub, [&](Ui& row_ui) { cards(row_ui, 40, &x); });
                for (int i = 0; i < 30; ++i) {
                    sub.label("Row " + std::to_string(i));
                }
            });
        });
    };
    rig.idle(3, ui);
    const float x0 = x;
    const float y0 = y;
    // Over the row: a sideways swipe moves it, a vertical wheel moves the
    // page.
    rig.frame({Event::pointer_moved(vec2(200.0f, 100.0f))}, ui);
    rig.frame({Event::scroll(vec2(-150.0f, 0.0f))}, ui);
    rig.idle(60, ui);
    FLUIDO_EXPECT_NEAR(x, x0 - 150.0f, 1.0);
    FLUIDO_EXPECT_NEAR(y, y0, 0.5);
    // Shift turns the wheel sideways.
    const Modifiers shift{true, false, false, false};
    rig.frame({Event::modifiers(shift), Event::scroll(vec2(0.0f, -100.0f))}, ui);
    rig.frame({Event::modifiers(Modifiers{})}, ui);
    rig.idle(60, ui);
    FLUIDO_EXPECT_NEAR(x, x0 - 250.0f, 1.0);
    rig.frame({Event::scroll(vec2(0.0f, -80.0f))}, ui);
    rig.idle(60, ui);
    FLUIDO_EXPECT_NEAR(y, y0 - 80.0f, 1.0);
    FLUIDO_EXPECT_NEAR(x, x0 - 250.0f, 1.0);
}

FLUIDO_TEST(interaction, long_lists_lay_out_only_visible_rows) {
    Rig rig;
    std::pair<std::size_t, std::size_t> drawn{0, 0};
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            ScrollArea area;
            area.set_height(300.0f);
            area.show_rows(
                ui, 24.0f, 100000,
                [&](Ui& sub, std::pair<std::size_t, std::size_t> rows) {
                    drawn = rows;
                    for (std::size_t i = rows.first; i < rows.second; ++i) {
                        sub.label("Row " + std::to_string(i));
                    }
                });
        });
    };
    rig.idle(3, ui);
    FLUIDO_EXPECT_EQ(drawn.first, std::size_t{0});
    FLUIDO_EXPECT(drawn.second - drawn.first < 20);
    rig.frame({Event::pointer_moved(vec2(200.0f, 200.0f))}, ui);
    for (int i = 0; i < 50; ++i) {
        rig.frame({Event::scroll(vec2(0.0f, -2000.0f))}, ui);
    }
    rig.idle(90, ui);
    const float stride = 24.0f + Theme{}.spacing;
    FLUIDO_EXPECT(static_cast<float>(drawn.first) >= 90000.0f / stride);
    FLUIDO_EXPECT(drawn.second - drawn.first < 20);
}

FLUIDO_TEST(interaction, drag_and_drop_moves_a_payload) {
    Rig rig;
    std::vector<std::string> left{"a", "b"};
    std::vector<std::string> right;
    Vec2 second_center;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            ui.horizontal([&](Ui& row) {
                row.vertical(200.0f, [&](Ui& col) {
                    for (std::size_t i = 0; i < left.size(); ++i) {
                        const std::string& s = left[i];
                        const Response r = drag_source(
                            col, Id::make("item", std::string_view(s)), i,
                            [&s](Ui& sub) { sub.button(std::string_view(s)); });
                        if (i == 1) {
                            second_center = r.rect.center();
                        }
                    }
                });
                const std::optional<std::size_t> got = drop_zone<std::size_t>(
                    row, Id::make("right"), vec2(200.0f, 200.0f), [&](Ui& zone) {
                        for (const std::string& s : right) {
                            zone.label(s);
                        }
                    });
                if (got) {
                    right.push_back(left[*got]);
                    left.erase(left.begin() + static_cast<std::ptrdiff_t>(*got));
                }
            });
        });
    };
    rig.idle(3, ui);
    // Second item of the left column onto the right zone.
    rig.drag(second_center, vec2(400.0f, 120.0f), ui);
    rig.idle(30, ui);
    FLUIDO_EXPECT(left == std::vector<std::string>{"a"});
    FLUIDO_EXPECT(right == std::vector<std::string>{"b"});
}

FLUIDO_TEST(interaction, reorder_moves_an_item_down) {
    Rig rig;
    std::vector<int> items{1, 2, 3, 4};
    std::vector<Rect> rects;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            rects.clear();
            reorder(ui, Id::make("list"), items, [&](Ui& sub, int item) {
                const Response r = sub.button("Item " + std::to_string(item));
                rects.push_back(r.rect);
            });
        });
    };
    rig.idle(3, ui);
    const Vec2 a = rects[0].center();
    const float b_y = rects[2].max.y;
    rig.drag(a, vec2(a.x, b_y - 4.0f), ui);
    rig.idle(10, ui);
    FLUIDO_EXPECT(items == std::vector<int>({2, 3, 1, 4}));
}

FLUIDO_TEST(interaction, reorder_makes_room_for_the_dragged_item) {
    Rig rig;
    std::vector<int> items{1, 2, 3, 4};
    std::map<int, float> tops;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            reorder(ui, Id::make("list"), items, [&](Ui& sub, int item) {
                const Response r = sub.button("Item " + std::to_string(item));
                tops[item] = r.rect.min.y;
            });
        });
    };
    rig.idle(3, ui);
    const std::map<int, float> rest = tops;
    const Vec2 start = vec2(100.0f, rest.at(1) + 10.0f);
    const Vec2 end = vec2(100.0f, rest.at(3) + 30.0f);
    rig.frame({Event::pointer_moved(start)}, ui);
    rig.frame({Event::pointer_down()}, ui);
    for (int i = 1; i <= 20; ++i) {
        rig.frame({Event::pointer_moved(start.lerp(end, static_cast<float>(i) / 20.0f))}, ui);
    }
    rig.idle(40, ui);
    // Items 2 and 3 move up into the place of item 1. Item 4 stays below
    // the gap that opened for item 1.
    FLUIDO_EXPECT_NEAR(tops.at(2), rest.at(1), 1.0);
    FLUIDO_EXPECT_NEAR(tops.at(3), rest.at(2), 1.0);
    FLUIDO_EXPECT_NEAR(tops.at(4), rest.at(4), 1.0);
}

namespace {

// Twenty buttons in a scroll area 200 points high. Returns the rectangle
// of every button in the last frame.
std::vector<Rect> scrolled_buttons(Rig& rig, const std::vector<Event>& events) {
    std::vector<Rect> rects;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            rects.clear();
            ScrollArea area;
            area.set_height(200.0f);
            area.show(ui, [&](Ui& sub) {
                for (int i = 0; i < 20; ++i) {
                    const Response r = sub.button("Button " + std::to_string(i));
                    rects.push_back(r.rect);
                }
            });
        });
    };
    rig.frame(events, ui);
    rig.idle(60, ui);
    return rects;
}

}  // namespace

FLUIDO_TEST(interaction, tab_scrolls_the_focused_widget_into_view) {
    Rig rig;
    const Rect view = rect(50.0f, 50.0f, 600.0f, 200.0f);
    std::vector<Rect> rects = scrolled_buttons(rig, {});
    // Button 14 starts out of view.
    FLUIDO_EXPECT(rects[14].min.y > view.max.y);
    for (int i = 0; i < 15; ++i) {
        rects = scrolled_buttons(rig, {Event::key(Key::Tab())});
    }
    FLUIDO_EXPECT(rects[14].min.y >= view.min.y && rects[14].max.y <= view.max.y);
}

FLUIDO_TEST(interaction, screen_reader_focus_scrolls_into_view) {
    Rig rig;
    const Rect view = rect(50.0f, 50.0f, 600.0f, 200.0f);
    rig.ctx.set_accessibility(true);
    scrolled_buttons(rig, {});
    std::optional<Id> target;
    for (const Node& n : rig.ctx.access_nodes()) {
        if (n.label == "Button 17") {
            target = n.id;
        }
    }
    FLUIDO_EXPECT(target.has_value());
    if (!target) {
        return;
    }
    const std::vector<Rect> rects =
        scrolled_buttons(rig, {Event::access(*target, Action::focus())});
    FLUIDO_EXPECT(rects[17].min.y >= view.min.y && rects[17].max.y <= view.max.y);
}

FLUIDO_TEST(interaction, undo_and_redo_in_a_text_field) {
    Rig rig;
    std::string s;
    const Modifiers ctrl{false, true, false, true};
    const Modifiers ctrl_shift{true, true, false, true};
    const Modifiers none{};
    std::vector<std::string> states;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            TextEdit field(&s);
            field.set_width(300.0f);
            ui.add(field);
        });
    };
    rig.idle(2, ui);
    rig.click(vec2(120.0f, 66.0f), ui);
    for (const char* c : {"o", "n", "e", " ", "t", "w", "o", "o"}) {
        rig.frame({Event::text(c)}, ui);
    }
    rig.frame({Event::key(Key::Backspace())}, ui);
    for (const Modifiers m : {ctrl, ctrl, ctrl, ctrl, ctrl_shift, ctrl_shift}) {
        rig.frame(
            {Event::modifiers(m), Event::key(Key::Char('z')), Event::modifiers(none)}, ui);
        rig.ctx.set_accessibility(true);
        rig.frame({}, ui);
        std::string value;
        for (const Node& n : rig.ctx.access_nodes()) {
            if (n.value) {
                value = *n.value;
                break;
            }
        }
        states.push_back(std::move(value));
        rig.ctx.set_accessibility(false);
    }
    // The backspace is a step of its own, typing undoes a word at a time.
    FLUIDO_EXPECT(
        states
        == std::vector<std::string>({"one twoo", "one ", "", "", "one ", "one twoo"}));
}

FLUIDO_TEST(interaction, input_method_composes_before_it_commits) {
    Rig rig;
    std::string s = "ab";
    int changed = 0;
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) {
            TextEdit field(&s);
            field.set_width(300.0f);
            const Response r = ui.add(field);
            changed += r.changed ? 1 : 0;
        });
    };
    rig.idle(2, ui);
    rig.click(vec2(300.0f, 66.0f), ui);
    rig.frame(
        {Event::preedit("\u306b\u307b", std::make_pair<std::size_t, std::size_t>(6, 6))}, ui);
    // Keys belong to the input method while it composes.
    rig.frame({Event::key(Key::Backspace())}, ui);
    // The caret is reported to the input method.
    FLUIDO_EXPECT(rig.ctx.ime_area.has_value());
    rig.frame({Event::preedit("", std::nullopt), Event::text("\u65e5\u672c")}, ui);
    FLUIDO_EXPECT(s == "ab\u65e5\u672c");
    FLUIDO_EXPECT_EQ(changed, 1);
}

FLUIDO_TEST(interaction, sidebar_selects_on_press_and_the_page_follows_in_the_same_frame) {
    Rig rig;
    std::size_t selected = 0;
    // The page is drawn before the sidebar, as in most apps.
    std::size_t shown = static_cast<std::size_t>(-1);
    const auto ui = [&](Context& ctx) {
        region(ctx, Id::make("page"), rect(300.0f, 0.0f, 800.0f, 600.0f), [&](Ui& ui) {
            shown = selected;
            ui.label("Page " + std::to_string(selected));
        });
        region(ctx, Id::make("sidebar"), rect(0.0f, 0.0f, 280.0f, 600.0f), [&](Ui& ui) {
            std::size_t s = selected;
            const std::vector<NavItem> items{{Icon::Home, "Home"}, {Icon::Star, "Starred"}};
            nav_list(ui, &s, items);
            selected = s;
        });
    };
    rig.idle(2, ui);
    // The second row, while the button is still down.
    rig.frame({Event::pointer_moved(vec2(100.0f, 60.0f))}, ui);
    rig.frame({Event::pointer_down()}, ui);
    FLUIDO_EXPECT_EQ(selected, std::size_t{1});
    FLUIDO_EXPECT_EQ(shown, std::size_t{1});
}

FLUIDO_TEST(interaction, hidden_content_keeps_state_but_draws_and_takes_nothing) {
    Rig rig;
    bool clicked = false;
    const auto ui = [&](Context& ctx) {
        ctx.hidden([&](Context& c) {
            region(c, Id::make("page"), rect(0.0f, 0.0f, 400.0f, 300.0f), [&](Ui& ui) {
                if (ui.button("Press").clicked) {
                    clicked = true;
                }
                ScrollArea area;
                area.set_height(100.0f);
                area.show(ui, [&](Ui& sub) {
                    for (int i = 0; i < 20; ++i) {
                        sub.label("Row " + std::to_string(i));
                    }
                });
            });
        });
    };
    rig.idle(2, ui);
    rig.click(vec2(40.0f, 15.0f), ui);
    rig.frame({Event::key(Key::Tab()), Event::key(Key::Enter())}, ui);
    // Hidden widgets do not react, and hidden content asks for no frames.
    FLUIDO_EXPECT(!clicked);
    FLUIDO_EXPECT(!rig.ctx.wants_repaint());
    // The text was shaped, so the page is warm when it is shown.
    FLUIDO_EXPECT(rig.ctx.text.cached_layouts() > 10);
}

FLUIDO_TEST(interaction, a_focused_field_sleeps_between_blinks) {
    Rig rig;
    std::string text = "Hello";
    const auto ui = [&](Context& ctx) {
        page(ctx, [&](Ui& ui) { ui.text_edit(&text, ""); });
    };
    rig.idle(2, ui);
    rig.click(vec2(80.0f, 62.0f), ui);
    rig.idle(60, ui);
    // A blinking caret does not draw every frame.
    FLUIDO_EXPECT(!rig.ctx.wants_repaint());
    const std::optional<double> at = rig.ctx.repaint_deadline();
    FLUIDO_EXPECT(at.has_value());
    if (at) {
        // The next blink is scheduled.
        FLUIDO_EXPECT(*at > rig.ctx.time);
        FLUIDO_EXPECT(*at - rig.ctx.time <= 0.56);
    }
}

FLUIDO_TEST(interaction, state_outlives_many_frames_of_a_busy_window) {
    Rig rig;
    const Id id = Id::make("remembered");
    rig.frame({}, [&](Context& ctx) { ctx.set(id, 42u); });
    // Two thousand frames in about 33 seconds: more than the frame limit,
    // less than the time limit.
    for (int i = 0; i < 2000; ++i) {
        rig.frame({}, [](Context&) {});
    }
    std::optional<unsigned> kept;
    rig.frame({}, [&](Context& ctx) { kept = ctx.try_get<unsigned>(id); });
    FLUIDO_EXPECT(kept.has_value());
    FLUIDO_EXPECT(kept.has_value() && *kept == 42u);
}
