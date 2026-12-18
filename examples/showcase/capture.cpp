// Renders the showcase without a window. Port of
// examples/showcase/src/capture.rs.

#include "capture.hpp"

#include "image_io.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <utility>

namespace fluido::showcase {

namespace {

/// Cubic smoothstep between 0 and 1, the ease the gestures use.
float ease(float t) {
    return t * t * (3.0f - 2.0f * t);
}

std::expected<void, std::string> write_file(const std::string& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return std::unexpected("cannot write " + path);
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!out) {
        return std::unexpected("cannot write " + path);
    }
    return {};
}

/// Renders `frames` frames, calling `events(i)` for the events of frame `i`
/// and saving every frame.
std::expected<void, std::string> record(
    Rig& rig, const std::string& folder, std::size_t frames,
    const std::function<std::vector<Event>(std::size_t)>& events) {
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    if (ec) {
        return std::unexpected("cannot create " + folder + ": " + ec.message());
    }
    char path[512];
    for (std::size_t i = 0; i < frames; ++i) {
        std::vector<Event> list = events(i);
        rig.step(list);
        std::snprintf(path, sizeof path, "%s/%04zu.png", folder.c_str(), i);
        if (auto saved = rig.save(path); !saved) {
            return std::unexpected(saved.error());
        }
    }
    return {};
}

/// Renders `frames` frames, calling `events(i)` for the events of frame `i`
/// and saving every other frame, 30 per second.
std::expected<void, std::string> clip(
    Rig& rig, const std::string& folder, std::size_t frames,
    const std::function<std::vector<Event>(std::size_t)>& events) {
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    if (ec) {
        return std::unexpected("cannot create " + folder + ": " + ec.message());
    }
    char path[512];
    for (std::size_t i = 0; i < frames; ++i) {
        std::vector<Event> list = events(i);
        rig.step(list);
        if (i % 2 == 0) {
            std::snprintf(path, sizeof path, "%s/%04zu.png", folder.c_str(), i / 2);
            if (auto saved = rig.save(path); !saved) {
                return std::unexpected(saved.error());
            }
        }
    }
    return {};
}

/// Moves through `keys`, one segment every `per` frames after `start`.
Vec2 along(const std::vector<Vec2>& keys, std::size_t i, std::size_t start, float per) {
    const float t = (static_cast<float>(i) - static_cast<float>(start)) / per;
    const std::size_t k =
        std::min<std::size_t>(static_cast<std::size_t>(std::max(0.0f, t)), keys.size() - 2);
    return keys[k].lerp(keys[k + 1], ease(std::clamp(t - static_cast<float>(k), 0.0f, 1.0f)));
}

}  // namespace

std::size_t wallpaper_for(Page page) {
    switch (page) {
        case Page::Player:
        case Page::Text:
            return DUNES;
        case Page::Buttons:
        case Page::Menus:
        case Page::Feedback:
        case Page::Lists:
            return PETALS;
        case Page::Controls:
        case Page::Windows:
            return AURORA;
        case Page::Selection:
        case Page::Settings:
        case Page::Lab:
            return RIBBONS;
    }
    return DUNES;
}

Rig::Rig(Headless&& made) : host(std::move(made)) {}

Rig::Rig(Rig&&) noexcept = default;
Rig& Rig::operator=(Rig&&) noexcept = default;

std::expected<Rig, std::string> Rig::make(
    std::uint32_t width, std::uint32_t height, float pixels_per_point) {
    auto made = Headless::make(width, height, pixels_per_point);
    if (!made) {
        return std::unexpected(made.error());
    }
    Rig rig{std::move(*made)};
    if (capture_quality) {
        rig.host.ctx.quality = *capture_quality;
    }
    rig.app.setup(rig.host.ctx);
    return rig;
}

void Rig::step(const std::vector<Event>& events) {
    host.step(app, DT, events);
}

void Rig::wait(std::size_t frames) {
    for (std::size_t i = 0; i < frames; ++i) {
        step({});
    }
}

void Rig::settle(double seconds) {
    host.settle(app, seconds);
}

void Rig::open(Page new_page, std::size_t new_wallpaper) {
    app.page = new_page;
    app.wallpaper = new_wallpaper;
    step({Event::pointer_up(), Event::key(Key::Escape())});
    step({Event::pointer_moved(vec2(-50.0f, -50.0f))});
    settle(1.5);
}

Vec2 Rig::mark(const char* name) const {
    return rect(name).center();
}

Rect Rig::rect(const char* name) const {
    return app.pages.marks.rect(name);
}

Vec2 Rig::slider_point(const char* name, float value) const {
    const Rect r = rect(name);
    // The thumb is 37 points wide and travels inside the track.
    return vec2(r.min.x + 18.5f + (r.width() - 37.0f) * value, r.center().y);
}

void Rig::move_to(const Vec2& at) {
    step({Event::pointer_moved(at)});
}

void Rig::press(const Vec2& at) {
    move_to(at);
    step({Event::pointer_down()});
}

void Rig::click(const Vec2& at) {
    press(at);
    step({Event::pointer_up()});
}

void Rig::drag(const Vec2& from, const Vec2& to, std::size_t frames) {
    for (std::size_t i = 1; i <= frames; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(frames);
        move_to(from.lerp(to, ease(t)));
    }
}

void Rig::reveal(const char* name) {
    const float below = mark(name).y - host.ctx.screen.height() * 0.4f;
    if (below > 0.0f) {
        const Vec2 over(mark(name).x, host.ctx.screen.height() * 0.5f);
        scroll(over, below);
    }
}

void Rig::scroll(const Vec2& over, float amount) {
    move_to(over);
    step({Event::scroll(vec2(0.0f, -amount))});
    settle(1.5);
}

std::expected<void, std::string> Rig::save(const std::string& path) const {
    const auto [width, height] = size();
    const std::vector<std::uint8_t> pixels = host.pixels();
    if (!save_png(path, width, height, pixels.data())) {
        return std::unexpected("cannot write " + path);
    }
    return {};
}

std::pair<std::uint32_t, std::uint32_t> Rig::size() const {
    const Vec2 screen = host.ctx.screen.size() * host.ctx.pixels_per_point;
    return {static_cast<std::uint32_t>(std::lround(screen.x)),
            static_cast<std::uint32_t>(std::lround(screen.y))};
}

std::expected<void, std::string> capture_pages(const std::string& dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        return std::unexpected("cannot create " + dir + ": " + ec.message());
    }
    auto made = Rig::make(1770, 1170, 1.5f);
    if (!made) {
        return std::unexpected(made.error());
    }
    Rig rig = std::move(*made);
    std::string report = rig.host.describe() + " at 1770 x 1170\n";
    char line[512];
    for (std::size_t i = 0; i < page_all().size(); ++i) {
        const Page page = page_all()[i];
        rig.open(page, wallpaper_for(page));
        // Average over steady frames.
        double ui_ms = 0.0;
        double encode_ms = 0.0;
        for (std::size_t f = 0; f < 30; ++f) {
            rig.step({});
            ui_ms += rig.host.info.ui_ms / 30.0;
            encode_ms += rig.host.info.encode_ms / 30.0;
        }
        const FrameStats gpu = rig.host.info.gpu;
        char gpu_ms[16];
        if (gpu.gpu_ms) {
            std::snprintf(gpu_ms, sizeof gpu_ms, "%.2f", *gpu.gpu_ms);
        } else {
            std::snprintf(gpu_ms, sizeof gpu_ms, "n/a");
        }
        std::snprintf(
            line, sizeof line,
            "%-20s ui %.2f ms, encode %.2f ms, gpu %s ms, %u passes, %u glass, %u shapes, "
            "%llu kpx captured, %llu kpx redrawn\n",
            page_title(page), ui_ms, encode_ms, gpu_ms, gpu.passes, gpu.glasses, gpu.shapes,
            static_cast<unsigned long long>(gpu.captured_px / 1000),
            static_cast<unsigned long long>(gpu.redrawn_px / 1000));
        report += line;
        char path[512];
        std::snprintf(path, sizeof path, "%s/page_%02zu.png", dir.c_str(), i);
        if (auto saved = rig.save(path); !saved) {
            return std::unexpected(saved.error());
        }
    }

    auto shot = [&](const char* name) {
        return rig.save(dir + "/shot_" + name + ".png");
    };

    // A page coming into focus right after switching to it.
    rig.open(Page::Buttons, PETALS);
    rig.app.page = Page::Feedback;
    rig.wait(6);
    if (auto r = shot("page_appear"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Buttons, PETALS);
    rig.press(rig.mark("regular button"));
    rig.wait(30);
    if (auto r = shot("press"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Buttons, PETALS);
    rig.reveal("split button");
    rig.click(rig.mark("split button"));
    rig.wait(7);
    if (auto r = shot("split"); !r) {
        return std::unexpected(r.error());
    }
    rig.wait(60);
    if (auto r = shot("split_open"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Menus, PETALS);
    rig.click(rig.mark("options menu"));
    rig.wait(8);
    if (auto r = shot("menu"); !r) {
        return std::unexpected(r.error());
    }
    rig.wait(60);
    if (auto r = shot("menu_open"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Player, DUNES);
    rig.scroll(rig.mark("player content"), 260.0f);
    if (auto r = shot("scroll"); !r) {
        return std::unexpected(r.error());
    }

    // An album cover grows from the grid into the detail view.
    rig.open(Page::Player, DUNES);
    rig.scroll(rig.mark("player content"), -1000.0f);
    rig.click(rig.mark("first album"));
    rig.wait(8);
    if (auto r = shot("album_morph"); !r) {
        return std::unexpected(r.error());
    }
    rig.wait(60);
    if (auto r = shot("album"); !r) {
        return std::unexpected(r.error());
    }
    rig.click(rig.mark("album back"));
    rig.settle(2.0);

    rig.open(Page::Selection, RIBBONS);
    const Vec2 tabs = rig.mark("tab bar");
    rig.press(tabs - vec2(154.0f, 0.0f));
    rig.wait(16);
    rig.drag(tabs - vec2(154.0f, 0.0f), tabs - vec2(30.0f, 0.0f), 14);
    if (auto r = shot("tabs"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Controls, AURORA);
    const Rect switch_rect = rig.rect("wifi switch");
    const Vec2 thumb(switch_rect.max.x - 20.0f, switch_rect.center().y);
    rig.press(thumb);
    rig.wait(16);
    rig.drag(thumb, thumb - vec2(16.0f, 0.0f), 14);
    if (auto r = shot("switch"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Feedback, PETALS);
    rig.click(rig.mark("alert button"));
    rig.wait(9);
    if (auto r = shot("alert_forming"); !r) {
        return std::unexpected(r.error());
    }
    rig.wait(51);
    if (auto r = shot("alert"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Feedback, PETALS);
    rig.click(rig.mark("toast button"));
    rig.wait(50);
    if (auto r = shot("toast"); !r) {
        return std::unexpected(r.error());
    }
    // Let the toast leave before the next shot.
    rig.settle(3.0);

    rig.open(Page::Windows, AURORA);
    rig.click(rig.mark("sheet button"));
    rig.wait(10);
    if (auto r = shot("sheet_forming"); !r) {
        return std::unexpected(r.error());
    }
    rig.wait(60);
    if (auto r = shot("sheet"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Lists, PETALS);
    rig.scroll(rig.mark("long list") + vec2(0.0f, -150.0f), 720.0f);
    if (auto r = shot("lists"); !r) {
        return std::unexpected(r.error());
    }
    const Rect tasks = rig.rect("task list");
    const Vec2 first(tasks.min.x + 60.0f, tasks.min.y + 20.0f);
    rig.press(first);
    rig.wait(16);
    rig.drag(first, first + vec2(10.0f, 140.0f), 14);
    rig.wait(20);
    if (auto r = shot("reorder"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Lists, PETALS);
    rig.scroll(rig.mark("long list") + vec2(0.0f, -150.0f), 720.0f);
    const Rect todo = rig.rect("todo list");
    const Vec2 card(todo.min.x + 60.0f, todo.min.y + 20.0f);
    rig.press(card);
    rig.wait(16);
    rig.drag(card, rig.mark("done list"), 14);
    rig.wait(20);
    if (auto r = shot("drop"); !r) {
        return std::unexpected(r.error());
    }

    // Light content over a dark wallpaper: small glass switches to dark.
    rig.app.appearance_index = 1;
    rig.open(Page::Buttons, AURORA);
    if (auto r = shot("adapt"); !r) {
        return std::unexpected(r.error());
    }
    rig.app.appearance_index = 0;

    rig.host.ctx.theme.glass_tint = 1.0f;
    rig.open(Page::Player, DUNES);
    if (auto r = shot("tinted"); !r) {
        return std::unexpected(r.error());
    }
    rig.host.ctx.theme.glass_tint = Theme::DEFAULT_GLASS_TINT();

    rig.host.ctx.theme.reduce_transparency = true;
    rig.host.ctx.theme.increase_contrast = true;
    rig.open(Page::Player, DUNES);
    if (auto r = shot("accessibility"); !r) {
        return std::unexpected(r.error());
    }

    if (auto r = write_file(dir + "/report.txt", report); !r) {
        return std::unexpected(r.error());
    }
    std::fputs(report.c_str(), stdout);
    return {};
}

std::expected<void, std::string> capture_preview(const std::string& dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        return std::unexpected("cannot create " + dir + ": " + ec.message());
    }
    auto made = Rig::make(2360, 1560, 2.0f);
    if (!made) {
        return std::unexpected(made.error());
    }
    Rig rig = std::move(*made);
    auto save = [&](const Rig& r, const char* name) {
        return r.save(dir + "/" + name + ".png");
    };

    // The material lab with each kind of glass.
    struct LabShot {
        const char* name;
        Material material;
        Vec2 position;
        float size;
        std::size_t wallpaper;
    };
    const LabShot lab_shots[] = {
        {"lab-clear", Material::CLEAR, vec2(905.0f, 190.0f), 200.0f, RIBBONS},
        {"lab-lens", Material::LENS.scaled(3.2f), vec2(880.0f, 195.0f), 190.0f, RIBBONS},
        {"lab-thick", Material::THICK, vec2(900.0f, 190.0f), 210.0f, RIBBONS},
        {"lab-regular", Material::REGULAR, vec2(560.0f, 130.0f), 160.0f, RIBBONS},
        {"lab-grid", Material::CLEAR, vec2(905.0f, 190.0f), 200.0f, GRID},
    };
    for (const LabShot& lab_shot : lab_shots) {
        rig.open(Page::Lab, lab_shot.wallpaper);
        PagesState::Lab& lab = rig.app.pages.lab;
        lab.material = lab_shot.material;
        lab.position = lab_shot.position;
        lab.size = lab_shot.size;
        rig.settle(2.0);
        if (auto r = save(rig, lab_shot.name); !r) {
            return std::unexpected(r.error());
        }
    }

    rig.open(Page::Player, DUNES);
    if (auto r = save(rig, "player"); !r) {
        return std::unexpected(r.error());
    }
    const Vec2 tabs = rig.mark("player tab bar");
    auto tab = [&](std::size_t i) {
        return vec2(tabs.x - 154.0f + 77.0f * static_cast<float>(i), tabs.y);
    };
    rig.press(tab(0));
    rig.wait(20);
    rig.drag(tab(0), tab(2), 24);
    rig.wait(24);
    if (auto r = save(rig, "player-blob"); !r) {
        return std::unexpected(r.error());
    }
    rig.open(Page::Player, AURORA);
    rig.scroll(rig.mark("player content"), 90.0f);
    if (auto r = save(rig, "player-dark"); !r) {
        return std::unexpected(r.error());
    }

    const std::pair<const char*, Page> named_pages[] = {
        {"buttons", Page::Buttons},     {"segments", Page::Selection},
        {"fields", Page::Text},         {"feedback", Page::Feedback},
        {"windows", Page::Windows},     {"lists", Page::Lists},
        {"settings", Page::Settings},
    };
    for (const auto& [name, page] : named_pages) {
        rig.open(page, wallpaper_for(page));
        if (auto r = save(rig, name); !r) {
            return std::unexpected(r.error());
        }
    }

    rig.open(Page::Buttons, PETALS);
    rig.reveal("split button");
    rig.click(rig.mark("split button"));
    rig.settle(2.0);
    if (auto r = save(rig, "buttons-split"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Controls, AURORA);
    rig.press(rig.slider_point("volume slider", 0.6f));
    rig.wait(40);
    if (auto r = save(rig, "sliders"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Menus, PETALS);
    rig.click(rig.mark("options menu"));
    rig.settle(1.5);
    if (auto r = save(rig, "menu"); !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Player, DUNES);
    rig.scroll(rig.mark("player content"), -1000.0f);
    rig.click(rig.mark("first album"));
    rig.settle(2.0);
    if (auto r = save(rig, "player-album"); !r) {
        return std::unexpected(r.error());
    }
    rig.click(rig.mark("album back"));
    rig.settle(2.0);

    // Clips. Each also gets the rectangle to crop it to, in pixels, in
    // `crops.txt`: name, x, y, width and height.
    std::string crops;
    auto crop = [&](const Rig& r, const char* name, const Rect& area) {
        const float scale = r.host.ctx.pixels_per_point;
        const Vec2 min = area.min * scale;
        const Vec2 size = area.size() * scale;
        auto even = [](float v) { return static_cast<int>(std::lround(v / 2.0f)) * 2; };
        char entry[160];
        std::snprintf(
            entry, sizeof entry, "%s %d %d %d %d\n", name, even(min.x), even(min.y),
            even(size.x), even(size.y));
        crops += entry;
    };

    rig.open(Page::Player, DUNES);
    const Vec2 player_tabs = rig.mark("player tab bar");
    auto player_tab = [&](std::size_t i) {
        return vec2(player_tabs.x - 154.0f + 77.0f * static_cast<float>(i), player_tabs.y);
    };
    const std::vector<Vec2> keys{
        player_tab(0), player_tab(3), player_tab(1), player_tab(4), player_tab(2)};
    crop(rig, "tabs", rig.rect("player tab bar").expand2(vec2(40.0f, 34.0f)));
    if (auto r = clip(
            rig, dir + "/frames-tabs", 210, [&](std::size_t i) {
                std::vector<Event> events{Event::pointer_moved(along(keys, i, 20, 34.0f))};
                if (i == 4) {
                    events.push_back(Event::pointer_down());
                }
                if (i == 176) {
                    events.push_back(Event::pointer_up());
                }
                return events;
            });
        !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Buttons, PETALS);
    rig.reveal("split button");
    const Vec2 plus = rig.mark("split button");
    const Rect button = rig.rect("split button");
    // The button and its four drops, which open to the right.
    const Rect drops = Rect::from_min_size(
        button.min, vec2(button.width() * 5.0f + 48.0f, button.height()));
    crop(rig, "split", drops.expand2(vec2(24.0f, 24.0f)));
    if (auto r = clip(
            rig, dir + "/frames-split", 210, [&](std::size_t i) -> std::vector<Event> {
                switch (i) {
                    case 0:
                        return {Event::pointer_moved(plus)};
                    case 12:
                    case 86:
                    case 140:
                    case 158:
                        return {Event::pointer_down()};
                    case 18:
                    case 92:
                    case 144:
                    case 162:
                        return {Event::pointer_up()};
                    default:
                        return {};
                }
            });
        !r) {
        return std::unexpected(r.error());
    }

    rig.open(Page::Controls, AURORA);
    std::vector<Vec2> slider_keys;
    for (float v : {0.6f, 0.95f, 0.15f, 0.8f, 0.4f, 0.6f}) {
        slider_keys.push_back(rig.slider_point("volume slider", v));
    }
    crop(rig, "slider", rig.rect("volume slider").expand2(vec2(30.0f, 22.0f)));
    if (auto r = clip(
            rig, dir + "/frames-slider", 270, [&](std::size_t i) {
                std::vector<Event> events{Event::pointer_moved(along(slider_keys, i, 36, 32.0f))};
                if (i == 10) {
                    events.push_back(Event::pointer_down());
                }
                if (i == 222) {
                    events.push_back(Event::pointer_up());
                }
                return events;
            });
        !r) {
        return std::unexpected(r.error());
    }
    return write_file(dir + "/crops.txt", crops);
}

std::expected<void, std::string> capture_motion(const std::string& dir) {
    auto made = Rig::make(1770, 1170, 1.5f);
    if (!made) {
        return std::unexpected(made.error());
    }
    Rig rig = std::move(*made);

    // Reorder: the first task goes down two places and is let go.
    rig.open(Page::Lists, PETALS);
    rig.scroll(rig.mark("long list") + vec2(0.0f, -150.0f), 720.0f);
    const Rect tasks = rig.rect("task list");
    const Vec2 first(tasks.min.x + 60.0f, tasks.min.y + 20.0f);
    const Vec2 to = first + vec2(14.0f, 100.0f);
    if (auto r = record(
            rig, dir + "/reorder", 90, [&](std::size_t i) -> std::vector<Event> {
                if (i == 0) {
                    return {Event::pointer_moved(first), Event::pointer_down()};
                }
                if (i >= 1 && i <= 10) {
                    return {};
                }
                if (i >= 11 && i <= 24) {
                    const float t = static_cast<float>(i - 10) / 14.0f;
                    return {Event::pointer_moved(first.lerp(to, ease(t)))};
                }
                if (i == 40) {
                    return {Event::pointer_up()};
                }
                return {};
            });
        !r) {
        return std::unexpected(r.error());
    }

    // Between lists: a card from "To do" is let go over "Done", away from
    // where it will land.
    rig.open(Page::Lists, PETALS);
    rig.scroll(rig.mark("long list") + vec2(0.0f, -150.0f), 720.0f);
    const Rect todo = rig.rect("todo list");
    const Rect done = rig.rect("done list");
    const Vec2 card(todo.min.x + 60.0f, todo.min.y + 50.0f);
    const Vec2 over(done.center().x + 40.0f, done.max.y - 30.0f);
    if (auto r = record(
            rig, dir + "/between", 90, [&](std::size_t i) -> std::vector<Event> {
                if (i == 0) {
                    return {Event::pointer_moved(card), Event::pointer_down()};
                }
                if (i >= 1 && i <= 10) {
                    return {};
                }
                if (i >= 11 && i <= 30) {
                    const float t = static_cast<float>(i - 10) / 20.0f;
                    return {Event::pointer_moved(card.lerp(over, ease(t)))};
                }
                if (i == 40) {
                    return {Event::pointer_up()};
                }
                return {};
            });
        !r) {
        return std::unexpected(r.error());
    }

    // Presses held for half a second, in light and dark.
    for (const auto& [name, appearance] :
         std::initializer_list<std::pair<const char*, std::size_t>>{
             {"press_light", 1}, {"press_dark", 2}}) {
        rig.app.appearance_index = appearance;
        rig.open(Page::Buttons, PETALS);
        const Vec2 at = rig.mark("regular button") + vec2(-20.0f, 4.0f);
        if (auto r = record(
                rig, dir + "/" + name, 70, [&](std::size_t i) -> std::vector<Event> {
                    if (i == 0) {
                        return {Event::pointer_moved(at), Event::pointer_down()};
                    }
                    if (i == 30) {
                        return {Event::pointer_up()};
                    }
                    return {};
                });
            !r) {
            return std::unexpected(r.error());
        }
    }
    for (const auto& [name, appearance] :
         std::initializer_list<std::pair<const char*, std::size_t>>{
             {"tabs_light", 1}, {"tabs_dark", 2}}) {
        rig.app.appearance_index = appearance;
        rig.open(Page::Selection, RIBBONS);
        const Vec2 tabs = rig.mark("tab bar");
        const Vec2 from = tabs - vec2(154.0f, 0.0f);
        const Vec2 to = tabs - vec2(0.0f, 0.0f);
        if (auto r = record(
                rig, dir + "/" + name, 100, [&](std::size_t i) -> std::vector<Event> {
                    if (i == 0) {
                        return {Event::pointer_moved(from), Event::pointer_down()};
                    }
                    if (i >= 21 && i <= 40) {
                        const float t = static_cast<float>(i - 20) / 20.0f;
                        return {Event::pointer_moved(from.lerp(to, ease(t)))};
                    }
                    if (i == 60) {
                        return {Event::pointer_up()};
                    }
                    return {};
                });
            !r) {
            return std::unexpected(r.error());
        }
    }
    rig.app.appearance_index = 0;

    // The album view, opened and closed three times, with the time of each
    // frame.
    std::string report;
    rig.open(Page::Player, DUNES);
    rig.scroll(rig.mark("player content"), -1000.0f);
    for (int round = 0; round < 3; ++round) {
        rig.click(rig.mark("first album"));
        for (int i = 0; i < 40; ++i) {
            const auto start = std::chrono::steady_clock::now();
            rig.step({});
            const double wall =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()
                * 1000.0;
            const FrameInfo& info = rig.host.info;
            char gpu_ms[16];
            if (info.gpu.gpu_ms_last) {
                std::snprintf(gpu_ms, sizeof gpu_ms, "%.2f", *info.gpu.gpu_ms_last);
            } else {
                std::snprintf(gpu_ms, sizeof gpu_ms, "n/a");
            }
            char line[256];
            std::snprintf(
                line, sizeof line,
                "open %d frame %02d: wall %.2f ms, ui %.2f ms, gpu %s ms, %u passes, "
                "%llu kpx captured\n",
                round, i, wall, info.ui_ms, gpu_ms, info.gpu.passes,
                static_cast<unsigned long long>(info.gpu.captured_px / 1000));
            report += line;
        }
        rig.click(rig.mark("album back"));
        rig.settle(2.0);
    }
    return write_file(dir + "/album.txt", report);
}

}  // namespace fluido::showcase
