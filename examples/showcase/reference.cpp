// Renders the slider and segmented control at the scale of the reference
// footage and plays the same gestures. Writes PNG frames. Port of
// examples/showcase/src/bin/reference.rs; the reference names the binary
// `reference`.
//
// ./build/release/examples/showcase/showcase-reference captures

#include "image_io.hpp"

#include <fluido/fluido.hpp>
#include <fluido/widgets/controls.hpp>
#include <fluido/widgets/slider.hpp>
#include <fluido/widgets/tab_bar.hpp>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace fluido;

constexpr float PPP = 3.33f;

constexpr float STORE_PPP = 2.6f;
constexpr float STORE_BAR_Y = 66.0f;

class SliderScene final : public App {
  public:
    void update(Context& ctx, const FrameInfo& info) override {
        (void)info;
        ctx.clear_color = Color::hex(0xD8D8D8);
        const Vec2 center = ctx.screen.center();
        const float width = 953.0f / PPP;
        const Rect rect = Rect::from_center_size(center + vec2(-2.0f, 2.0f), vec2(width, 36.0f));
        region(ctx, Id::make("s"), rect, [&](Ui& ui) {
            Slider slider(&v, 0.0f, 1.0f);
            slider.set_width(width)
                .set_tint(Color::hex(0x318DE2))
                .set_track_color(Color::hex(0xC4C4C4))
                .set_thumb_color(Color::hex(0xD9D9D9));
            ui.add(slider);
        });
    }

    float v = 0.0f;
};

class SegmentScene final : public App {
  public:
    void update(Context& ctx, const FrameInfo& info) override {
        (void)info;
        ctx.clear_color = Color::hex(0xDCDCDC);
        const float width = 717.0f / PPP;
        const float height = 150.0f / PPP;
        const float k = height / 34.0f;
        const Rect rect = Rect::from_min_size(vec2(142.0f, 88.0f) / PPP, vec2(width, height));
        region(ctx, Id::make("s"), rect, [&](Ui& ui) {
            Segmented segmented(&sel, {"For You", "Library"});
            segmented.fit()
                .set_width(width)
                .set_scale(k)
                .set_track_color(Color::hex(0xD0D0D0))
                .set_thumb_color(Color::hex(0xDDDDDD));
            ui.add(segmented);
        });
    }

    std::size_t sel = 0;
};

class TabScene final : public App {
  public:
    void update(Context& ctx, const FrameInfo& info) override {
        (void)info;
        ctx.clear_color = Color::hex(0xEFEFEF);
        const Rect screen = ctx.screen;
        const float width = screen.width();
        Painter painter = ctx.background();
        const Rect card{vec2(width * 0.052f, -300.0f), vec2(width * 0.948f, 300.0f)};
        painter.gradient(screen.expand(64.0f), 0.0f, Color::gray(0.92f), Color::gray(0.55f),
                         vec2(0.0f, 1.0f));
        painter.gradient(card, 0.0f, Color::hex(0x09090B), Color::hex(0x4B4247), vec2(1.0f, 0.0f));
        painter.shadow(
            Rect::from_center_size(vec2(width * 0.72f, 40.0f), vec2(90.0f, 60.0f)),
            Corner::capsule(), 30.0f, Color::white(0.45f));
        const Rect leaf = Rect::from_center_size(vec2(width * 0.585f, -8.0f), vec2(80.0f, 74.0f));
        painter.fill(leaf, Corner::capsule(), Color::hex(0xF4F0EA));
        painter.arc(
            vec2(width * 0.2f, 76.0f), 78.0f, 3.0f, 3.5f, 2.6f, Color::hex(0xFF9A6A),
            Color::hex(0x4FC3FF));
        painter.fill(
            Rect{vec2(width * 0.5f, 74.0f), vec2(width * 0.96f, 300.0f)}, 0.0f,
            Color::gray(0.42f));
        const std::vector<TabItem> tabs{
            {Icon::Home, "Today"},   {Icon::Plane, "Games"}, {Icon::Layers, "Apps"},
            {Icon::Grid, "Arcade"},  {Icon::Search, "Search"},
        };
        TabBar(&sel, tabs).show_at(ctx, Id::make("tabs"), vec2(width * 0.5f, 106.0f / 2.135f));
    }

    std::size_t sel = 0;
};

/// A tab bar over App Store like content, at the scale of the iOS 27 clips
/// the reference footage comes from.
class StoreScene final : public App {
  public:
    void update(Context& ctx, const FrameInfo& info) override {
        (void)info;
        ctx.theme.dark = dark;
        const Color background = dark ? Color::BLACK() : Color::WHITE();
        const Color foreground = dark ? Color::WHITE() : Color::BLACK();
        ctx.clear_color = background;
        const float width = ctx.screen.width();
        Painter painter = ctx.background();
        painter.fill(
            Rect::from_min_size(vec2(24.0f, -10.0f), vec2(70.0f, 44.0f)), Corner::capsule(),
            Color::hex(0xF5A31B));
        painter.fill(
            Rect::from_min_size(vec2(40.0f, -4.0f), vec2(36.0f, 30.0f)), Corner::capsule(),
            background);
        auto big =
            ctx.text.layout("This week's favourites", TextStyle::make(19.0f).with_weight(Weight::Bold));
        auto top = ctx.text.layout("with friends", TextStyle::make(12.0f).with_weight(Weight::Semibold));
        auto small =
            ctx.text.layout("Share the moment", TextStyle::make(8.0f).with_weight(Weight::Semibold));
        Painter text_painter = ctx.background();
        text_painter.text(vec2(24.0f, 88.0f), big, foreground);
        text_painter.text(vec2(104.0f, -4.0f), top, foreground);
        text_painter.text(vec2(104.0f, 14.0f), small, Color::gray(0.55f));
        const std::vector<TabItem> tabs{
            {Icon::Home, "Today"},   {Icon::Plane, "Games"}, {Icon::Layers, "Apps"},
            {Icon::Grid, "Arcade"},  {Icon::Search, "Search"},
        };
        TabBar(&sel, tabs).show_at(ctx, Id::make("tabs"), vec2(width * 0.5f, STORE_BAR_Y));
    }

    std::size_t sel = 0;
    bool dark = false;
};

void save(const Headless& host, std::uint32_t width, std::uint32_t height, const std::string& path) {
    const std::vector<std::uint8_t> pixels = host.pixels();
    if (!fluido::showcase::save_png(path, width, height, pixels.data())) {
        std::fprintf(stderr, "cannot write %s\n", path.c_str());
        std::abort();
    }
}

float ease(float t) {
    return t * t * (3.0f - 2.0f * t);
}

/// Plays a press, a hold, a drag across two tabs and a release, and writes
/// every other frame (30 per second) to `dir/store_NAME/`.
void store(const std::string& dir, bool dark) {
    constexpr std::uint32_t width = 1180;
    constexpr std::uint32_t height = 330;
    auto made = Headless::make(width, height, STORE_PPP);
    if (!made) {
        std::fprintf(stderr, "gpu: %s\n", made.error().c_str());
        std::abort();
    }
    Headless& host = *made;
    host.ctx.theme.adaptive = false;
    host.ctx.theme.accent = Color::hex(0x0A84FF);
    StoreScene app;
    app.sel = 2;
    app.dark = dark;
    const char* const name = dark ? "dark" : "light";
    const std::string folder = dir + "/store_" + name;
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    if (ec) {
        std::fprintf(stderr, "cannot create %s\n", folder.c_str());
        std::abort();
    }
    const double dt = 1.0 / 60.0;
    const float cx = static_cast<float>(width) / STORE_PPP * 0.5f;
    auto tab = [&](float i) { return vec2(cx + (i - 2.0f) * 77.0f, STORE_BAR_Y); };
    host.settle(app, 1.0);
    std::size_t frame = 0;
    auto run = [&](const std::vector<Event>& events) {
        host.step(app, dt, events);
        if (frame % 2 == 0) {
            char path[512];
            std::snprintf(path, sizeof path, "%s/%04zu.png", folder.c_str(), frame / 2);
            save(host, width, height, path);
        }
        ++frame;
    };
    run({Event::pointer_moved(tab(2.0f))});
    for (int i = 0; i < 9; ++i) {
        run({});
    }
    run({Event::pointer_down()});
    for (int i = 0; i < 23; ++i) {
        run({});
    }
    // Two tabs to the left in about half a second, as in the clip.
    for (int i = 1; i <= 32; ++i) {
        const float t = ease(static_cast<float>(i) / 32.0f);
        run({Event::pointer_moved(tab(2.0f - 2.0f * t))});
    }
    for (int i = 0; i < 30; ++i) {
        run({});
    }
    for (int i = 1; i <= 16; ++i) {
        const float t = ease(static_cast<float>(i) / 16.0f);
        run({Event::pointer_moved(tab(1.0f * t))});
    }
    run({Event::pointer_up()});
    for (int i = 0; i < 50; ++i) {
        run({});
    }
    // A tap on another tab.
    run({Event::pointer_moved(tab(3.0f))});
    run({Event::pointer_down()});
    for (int i = 0; i < 5; ++i) {
        run({});
    }
    run({Event::pointer_up()});
    for (int i = 0; i < 60; ++i) {
        run({});
    }
}

/// Tab bar at the scale of the third clip, at one transparency setting.
void tabs(const std::string& dir, const char* name, float frost) {
    constexpr std::uint32_t width = 960;
    constexpr std::uint32_t height = 230;
    constexpr float ppp = 2.135f;
    auto made = Headless::make(width, height, ppp);
    if (!made) {
        std::fprintf(stderr, "gpu: %s\n", made.error().c_str());
        std::abort();
    }
    Headless& host = *made;
    host.ctx.theme.glass_tint = frost;
    host.ctx.theme.adaptive = false;
    host.ctx.theme.accent = Color::hex(0x0068F0);
    TabScene app;
    app.sel = 4;
    const double dt = 1.0 / 60.0;
    auto at = [&](float x) { return vec2(x, 106.0f) / ppp; };
    host.settle(app, 1.0);
    save(host, width, height, dir + "/tab_" + name + "_rest.png");
    host.step(app, dt, {Event::pointer_moved(at(808.0f))});
    host.step(app, dt, {Event::pointer_down()});
    for (int i = 0; i < 40; ++i) {
        host.step(app, dt, {});
    }
    save(host, width, height, dir + "/tab_" + name + "_lift.png");
    for (int i = 0; i < 36; ++i) {
        const float x = 808.0f - 253.0f * (static_cast<float>(i) / 35.0f);
        host.step(app, dt, {Event::pointer_moved(at(x))});
    }
    for (int i = 0; i < 30; ++i) {
        host.step(app, dt, {});
    }
    save(host, width, height, dir + "/tab_" + name + "_between.png");
    for (int i = 0; i < 12; ++i) {
        const float x = 555.0f + 92.0f * (static_cast<float>(i) / 11.0f);
        host.step(app, dt, {Event::pointer_moved(at(x))});
    }
    for (int i = 0; i < 40; ++i) {
        host.step(app, dt, {});
    }
    save(host, width, height, dir + "/tab_" + name + "_on.png");
}

}  // namespace

int main(int argc, char** argv) {
    using namespace fluido;
    const std::vector<std::string> args(argv + (argc > 0 ? 1 : 0), argv + argc);
    const std::string dir = args.size() > 0 ? args[0] : "captures";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        std::fprintf(stderr, "cannot create %s\n", dir.c_str());
        return 1;
    }
    if (args.size() > 1 && args[1] == "store") {
        store(dir, false);
        store(dir, true);
        return 0;
    }

    {
        constexpr std::uint32_t width = 1080;
        constexpr std::uint32_t height = 318;
        auto made = Headless::make(width, height, PPP);
        if (!made) {
            std::fprintf(stderr, "gpu: %s\n", made.error().c_str());
            return 1;
        }
        Headless& host = *made;
        std::puts(host.describe().c_str());
        SliderScene app;
        app.v = 0.54f;
        host.settle(app, 1.0);
        save(host, width, height, dir + "/slider_rest.png");
        const double dt = 1.0 / 60.0;
        auto at = [&](float x) { return vec2(x, 160.0f) / PPP; };
        host.step(app, dt, {Event::pointer_moved(at(590.0f))});
        host.step(app, dt, {Event::pointer_down()});
        for (int i = 0; i < 40; ++i) {
            host.step(app, dt, {});
            if (i == 4) {
                save(host, width, height, dir + "/slider_mid.png");
            }
        }
        save(host, width, height, dir + "/slider_lift.png");
        for (int i = 0; i < 12; ++i) {
            host.step(app, dt, {Event::pointer_moved(at(590.0f - 30.0f * static_cast<float>(i)))});
        }
        save(host, width, height, dir + "/slider_fast.png");
        for (int i = 0; i < 10; ++i) {
            host.step(app, dt, {});
            if (i == 7) {
                save(host, width, height, dir + "/slider_stop.png");
            }
        }
    }

    {
        constexpr std::uint32_t width = 1080;
        constexpr std::uint32_t height = 334;
        auto made = Headless::make(width, height, PPP);
        if (!made) {
            std::fprintf(stderr, "gpu: %s\n", made.error().c_str());
            return 1;
        }
        Headless& host = *made;
        SegmentScene app;
        host.settle(app, 1.0);
        save(host, width, height, dir + "/seg_rest.png");
        const double dt = 1.0 / 60.0;
        auto at = [&](float x) { return vec2(x, 160.0f) / PPP; };
        host.step(app, dt, {Event::pointer_moved(at(320.0f))});
        host.step(app, dt, {Event::pointer_down()});
        for (int i = 0; i < 40; ++i) {
            host.step(app, dt, {});
        }
        save(host, width, height, dir + "/seg_lift.png");
        for (int i = 0; i < 30; ++i) {
            host.step(app, dt, {Event::pointer_moved(at(320.0f + 5.0f * static_cast<float>(i)))});
        }
        save(host, width, height, dir + "/seg_drag.png");
        for (int i = 0; i < 12; ++i) {
            host.step(app, dt, {Event::pointer_moved(at(470.0f + 25.0f * static_cast<float>(i)))});
        }
        save(host, width, height, dir + "/seg_fast.png");
        host.step(app, dt, {Event::pointer_up()});
        host.settle(app, 2.0);
        save(host, width, height, dir + "/seg_done.png");
        std::printf("selected %zu\n", app.sel);
    }

    const std::pair<const char*, float> frost_levels[] = {
        {"clear", 0.0f},
        {"default", Theme::DEFAULT_GLASS_TINT()},
        {"tinted", 1.0f},
    };
    for (const auto& [name, frost] : frost_levels) {
        tabs(dir, name, frost);
    }
    return 0;
}
