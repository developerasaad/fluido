// A music app: content scrolls below a floating mini player and tab bar,
// the case Liquid Glass is made for. Port of pages/player.rs.

#include "pages.hpp"
#include "showcase.hpp"

#include <fluido/widgets/button.hpp>
#include <fluido/widgets/press.hpp>
#include <fluido/widgets/slider.hpp>
#include <fluido/widgets/tab_bar.hpp>

#include <cstdio>
#include <functional>

namespace fluido::showcase {

namespace {

const std::pair<const char*, const char*> SONGS[] = {
    {"Slow Light", "Nadir Field"},
    {"Glass Harbor", "Ana Vell"},
    {"Refraction", "Low Tide Choir"},
    {"Paper Moons", "Iris & the Static"},
    {"Ferry at Six", "Odeon"},
    {"Salt Lines", "Mira Holt"},
    {"Afterglow", "Northern Post"},
    {"Two Rivers", "Kestrel"},
    {"Clear Weather", "Sun Parlor"},
    {"Night Ferry", "Odeon"},
    {"Undertow", "Ana Vell"},
    {"Halcyon", "Mira Holt"},
};
constexpr std::size_t SONG_COUNT = sizeof(SONGS) / sizeof(SONGS[0]);

const TabItem TABS[] = {
    {Icon::Home, "Home"},  {Icon::Grid, "New"},     {Icon::Wifi, "Radio"},
    {Icon::Music, "Library"}, {Icon::Search, "Search"},
};
constexpr std::size_t TAB_COUNT = sizeof(TABS) / sizeof(TABS[0]);

/// The song in the mini player.
constexpr std::size_t NOW_PLAYING = 2;

/// The view that shows an album cover, for `Context::morph`.
Id cover_view(bool detail) {
    return Id::make(detail ? "album detail" : "album grid");
}

/// Draws an album cover that morphs between the grid and the detail view.
/// Returns the response of its place in the layout.
Response album_cover(Ui& ui, std::size_t album, ImageId image, float size, bool detail) {
    Response response = ui.allocate_response(vec2(size, size), Sense::Click);
    const Id key = Id::make("album cover", static_cast<std::uint64_t>(album));
    const Rect shown = ui.ctx->morph(key, cover_view(detail), response.rect);
    const Corner corner = Corner::radius_of(detail ? 22.0f : 14.0f);
    if (ui.ctx->is_morphing(key)) {
        // On its way, the cover flies above everything else on the page.
        // Its shadow sinks back as it lands, so arriving has no visible
        // step.
        const Rect& rest = response.rect;
        const float away = (shown.center() - rest.center()).length()
            + (shown.size() - rest.size()).length();
        const float lifted = std::min(away / 60.0f, 1.0f);
        const std::size_t layer = ui.ctx->layer(Id::make("flying cover"), Order::Content);
        Painter painter = ui.ctx->painter(layer, ui.clip);
        painter.mask = ui.mask;
        painter.shadow(
            shown.translate(vec2(0.0f, 8.0f * lifted)), corner, 18.0f,
            Color::black(0.25f * lifted));
        painter.image(shown, corner, image, rect(0.0f, 0.0f, 1.0f, 1.0f), Color::WHITE());
    } else {
        ui.painter().image(shown, corner, image, rect(0.0f, 0.0f, 1.0f, 1.0f), Color::WHITE());
    }
    if (response.hovered) {
        ui.ctx->cursor = Cursor::Pointer;
    }
    return response;
}

void songs(
    Ui& ui, std::optional<std::size_t>& open, const std::function<ImageId(std::size_t)>& cover,
    Marks& marks, float appear) {
    ui.opacity = appear;
    ui.heading("New Releases");
    const std::size_t columns = std::clamp<std::size_t>(
        static_cast<std::size_t>(ui.available_width() / 190.0f), 2, 5);
    for (std::size_t start = 0; start < SONG_COUNT; start += columns) {
        ui.grid(columns, 20.0f, [&](Ui& cell, std::size_t column) {
            const std::size_t album = start + column;
            if (album >= SONG_COUNT) {
                return;
            }
            cell.spacing = 3.0f;
            const float width = cell.available_width();
            const float saved = std::exchange(cell.opacity, 1.0f);
            const Response response =
                album_cover(cell, album, cover(album), width, false);
            cell.opacity = saved;
            if (album == 0) {
                marks.set("first album", response.rect);
            }
            if (response.clicked) {
                open = album;
            }
            cell.space(4.0f);
            cell.strong(SONGS[album].first);
            cell.secondary(SONGS[album].second);
        });
    }
    ui.heading("Made for You");
    for (std::size_t i = 0; i < 8; ++i) {
        const auto& [title, artist] = SONGS[i];
        ui.horizontal([&](Ui& row) {
            row.image(cover(i + 5), vec2(48.0f, 48.0f), Corner::radius_of(9.0f));
            row.vertical(260.0f, [&](Ui& column) {
                column.spacing = 1.0f;
                column.strong(title);
                column.secondary(artist);
            });
        });
        ui.separator();
    }
}

void album_detail(
    Ui& ui, std::optional<std::size_t>& open, std::size_t album,
    const std::function<ImageId(std::size_t)>& cover, Marks& marks, float appear) {
    const auto& [title, artist] = SONGS[album];
    ui.opacity = appear;
    Button back("New Releases");
    back.set_icon(Icon::ChevronLeft).plain();
    const Response back_response = ui.add(back);
    marks.set("album back", back_response.rect);
    if (back_response.clicked || ui.ctx->input.take_key(Key::Escape())) {
        open = std::nullopt;
    }
    ui.horizontal([&](Ui& row) {
        row.opacity = 1.0f;
        album_cover(row, album, cover(album), 260.0f, true);
        row.opacity = appear;
        row.vertical(320.0f, [&](Ui& column) {
            column.heading(title);
            column.subheading(artist);
            column.secondary("Album, 2026");
            column.space(8.0f);
            column.horizontal([&](Ui& actions) {
                Button play("Play");
                play.set_icon(Icon::Play).prominent();
                actions.add(play);
                Button shuffle("Shuffle");
                actions.add(shuffle);
            });
        });
    });
    for (std::size_t i = 0; i < 6; ++i) {
        const auto& [song, unused] = SONGS[(album + i) % SONG_COUNT];
        (void)unused;
        ui.horizontal([&](Ui& row) {
            row.vertical(32.0f, [&](Ui& number) {
                number.secondary(std::to_string(i + 1));
            });
            row.label(song);
        });
        ui.separator();
    }
}

void mini_player(
    PagesState::Player& state, Context& ctx, const std::function<ImageId(std::size_t)>& cover,
    const Rect& bar) {
    const Material material = ctx.theme.regular;
    Panel panel(Id::make("mini player"), bar);
    panel.set_corner(Corner::capsule()).set_material(material).set_padding(0.0f).adaptive();
    std::move(panel).show(ctx, [&](Ui& ui) {
        const Rect art =
            Rect::from_min_size(bar.min + vec2(14.0f, 11.0f), vec2(38.0f, 38.0f));
        ui.painter().image(
            art, Corner::radius_of(9.0f), cover(NOW_PLAYING), rect(0.0f, 0.0f, 1.0f, 1.0f),
            Color::WHITE());
        const Rect text = Rect{vec2(art.max.x + 12.0f, bar.min.y + 12.0f), bar.max};
        ui.in_rect("song", text, [&](Ui& song) {
            song.spacing = 0.0f;
            song.strong(SONGS[NOW_PLAYING].first);
            song.caption(SONGS[NOW_PLAYING].second);
        });
        const Rect controls = Rect{vec2(bar.max.x - 148.0f, bar.min.y), bar.max};
        ui.row_in_rect("controls", controls, [&](Ui& row) {
            row.spacing = 4.0f;
            const Icon play_pause = state.playing ? Icon::Pause : Icon::Play;
            for (const Icon icon : {Icon::Backward, play_pause, Icon::Forward}) {
                const Response response =
                    row.allocate_response(vec2(42.0f, 42.0f), Sense::Click);
                const PressEffect press = PressEffect::update(*row.ctx, response, 1.0f);
                const Color fill = row.surface.fill_color();
                const Color color = row.surface.text_color();
                Painter painter = row.painter();
                painter.fill(press.rect, Corner::capsule(), fill.fade(press.hover));
                painter.icon(
                    press.rect.center(), 22.0f * press.scale, icon, color);
                if (response.clicked && icon == play_pause) {
                    state.playing = !state.playing;
                }
            }
        });
    });
}

}  // namespace

void show_player(
    PagesState::Player& state, Marks& marks, const std::vector<ImageId>& covers, Context& ctx,
    const Rect& area) {
    const auto cover = [&](std::size_t i) {
        if (covers.empty()) {
            return ImageId();
        }
        return covers[i % covers.size()];
    };
    const Rect sheet =
        Rect{vec2(area.min.x, 14.0f), vec2(area.max.x - 14.0f, area.max.y - 14.0f)};
    region(ctx, Id::make("player"), area, [&](Ui& ui) {
        const Color background = ui.ctx->theme.background_color();
        ui.painter().fill(sheet, 26.0f, background);
        ui.mask = ui.painter().add_mask(sheet, 26.0f, false, {});
        ui.clip = sheet;
        const Tuning tuning = ui.ctx->tuning(Tuning::make(0.34f, 1.0f));
        if (state.appear.step(1.0f, tuning, ui.ctx->dt)) {
            ui.ctx->request_repaint();
        }
        const float appear = state.appear.value;
        const std::optional<std::size_t> before = state.album;
        ui.in_rect("content", sheet, [&](Ui& content) {
            // The bottom inset keeps the last rows clear of the floating
            // bars.
            const Rect rect = content.scope([&](Ui& scrolled) {
                ScrollArea scroll;
                scroll.set_id(before.has_value() ? "album" : "songs")
                    .set_insets(24.0f, 170.0f);
                scroll.show(scrolled, [&](Ui& list) {
                    list.spacing = 14.0f;
                    list.padded(vec2(26.0f, 0.0f), [&](Ui& inner) {
                        if (before) {
                            album_detail(inner, state.album, *before, cover, marks, appear);
                        } else {
                            songs(inner, state.album, cover, marks, appear);
                        }
                    });
                });
            });
            marks.set("player content", rect);
        });
        // The list and the album page come into focus as they appear. The
        // flying cover is on a layer of its own and stays sharp.
        ui.painter().blur(sheet.shrink(1.0f), 25.0f, 8.0f * (1.0f - appear));
        if (state.album != before) {
            // The click came in a frame that still drew the old view. Ask
            // for the next one now, or the window waits for the pointer to
            // move.
            state.appear = Spring::make(0.0f);
            ui.ctx->request_repaint();
        }
    });

    if (state.playing) {
        state.position = std::fmod(state.position + ctx.dt / 210.0f, 1.0f);
    }
    const float center_x = sheet.center().x;
    const float bottom = area.max.y - 30.0f;
    mini_player(
        state, ctx, cover,
        Rect::from_center_size(vec2(center_x, bottom - 104.0f), vec2(452.0f, 60.0f)));
    const Vec2 tab_center = vec2(center_x, bottom - 31.0f);
    const std::vector<TabItem> tabs(TABS, TABS + TAB_COUNT);
    TabBar(&state.tab, tabs).show_at(ctx, Id::make("player tabs"), tab_center);
    marks.set("player tab bar", Rect::from_center_size(tab_center, vec2(400.0f, 62.0f)));
}

}  // namespace fluido::showcase
