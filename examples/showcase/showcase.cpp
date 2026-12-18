// The showcase application. Port of the Showcase app in
// examples/showcase/src/main.rs.

#include "showcase.hpp"

#include "art.hpp"

#include <fluido/widgets/controls.hpp>
#include <fluido/widgets/list.hpp>
#include <fluido/widgets/menu.hpp>
#include <fluido/widgets/panel.hpp>
#include <fluido/widgets/slider.hpp>

#include <algorithm>
#include <utility>

namespace fluido::showcase {

/// Width of the sidebar, in points.
constexpr float SIDEBAR_WIDTH = 232.0f;
/// Gap between the window edge, the sidebar and the page.
constexpr float MARGIN = 14.0f;

Showcase::Showcase()
    : page(Page::Player), wallpaper(0), appearance_index(0) {}

Showcase::Appearance Showcase::appearance() const {
    return static_cast<Appearance>(std::min<std::size_t>(appearance_index, 2));
}

void Showcase::setup(Context& ctx) {
    covers.reserve(12);
    for (std::size_t i = 0; i < 12; ++i) {
        covers.push_back(ctx.add_image(280, 280, cover(i, 280)));
    }
}

void Showcase::update(Context& ctx, const FrameInfo& info) {
    draw_wallpaper(ctx);
    const Rect screen = ctx.screen;
    const Rect sidebar{vec2(MARGIN, MARGIN),
                       vec2(MARGIN + SIDEBAR_WIDTH, screen.max.y - MARGIN)};
    const Rect page_area{vec2(sidebar.max.x + MARGIN, 0.0f), screen.max};
    show_page(*this, ctx, info, page_area);
    draw_sidebar(ctx, sidebar);
}

void Showcase::file_dropped(Context& ctx, const std::string& path) {
    if (auto image = load_image(path, 2400)) {
        dropped_image_ = std::move(image);
    } else {
        ctx.toast(Icon::Warning, "Cannot open image: " + path);
    }
    ctx.request_repaint();
}

void Showcase::draw_wallpaper(Context& ctx) {
    std::optional<DecodedImage> new_image;
    if (dropped_image_) {
        wallpaper = wallpaper_count();
        new_image = std::move(dropped_image_);
        dropped_image_.reset();
    } else if (wallpaper_shown_ != std::optional<std::size_t>(wallpaper)
               && wallpaper < wallpaper_count()) {
        DecodedImage rendered;
        rendered.width = 1800;
        rendered.height = 1200;
        rendered.rgba = WALLPAPERS[wallpaper].render(1800, 1200);
        new_image = std::move(rendered);
    }
    if (new_image) {
        if (wallpaper_image_) {
            ctx.remove_image(*wallpaper_image_);
        }
        wallpaper_image_ = ctx.add_image(
            new_image->width, new_image->height, std::move(new_image->rgba));
        wallpaper_aspect_ =
            static_cast<float>(new_image->width) / static_cast<float>(new_image->height);
        wallpaper_shown_ = wallpaper;
    }

    const bool wallpaper_is_dark =
        wallpaper < wallpaper_count() && WALLPAPERS[wallpaper].dark;
    ctx.theme.dark = [this, wallpaper_is_dark]() {
        switch (appearance()) {
            case Appearance::Auto:
                return wallpaper_is_dark;
            case Appearance::Light:
                return false;
            case Appearance::Dark:
                return true;
        }
        return false;
    }();

    if (!wallpaper_image_) {
        return;
    }
    // Cover the window and keep the proportions of the image.
    const Vec2 size = ctx.screen.size();
    const float aspect = size.x / std::max(1.0f, size.y);
    float u = 0.0f;
    float v = 0.0f;
    if (aspect > wallpaper_aspect_) {
        u = 1.0f;
        v = wallpaper_aspect_ / aspect;
    } else {
        u = aspect / wallpaper_aspect_;
        v = 1.0f;
    }
    Rect uv = Rect::from_center_size(vec2(0.5f, 0.5f), vec2(u, v));
    // The scene is slightly larger than the window, so glass at the edge has
    // something to bend. Stretch the image into that border too.
    const Vec2 border(64.0f, 64.0f);
    const Rect rect{ctx.screen.min, ctx.screen.max + border};
    const Vec2 grow(
        uv.width() * border.x / std::max(1.0f, size.x),
        uv.height() * border.y / std::max(1.0f, size.y));
    uv.max = uv.max + grow;
    Painter painter = ctx.background();
    painter.image(rect, 0.0f, *wallpaper_image_, uv, Color::WHITE());
}

void Showcase::draw_sidebar(Context& ctx, const Rect& rect) {
    Panel panel(Id::make("sidebar"), rect);
    panel.set_corner(26.0f).set_padding(12.0f);
    std::move(panel).show(ctx, [&](Ui& ui) {
        ui.padded(vec2(8.0f, 4.0f), [](Ui& inner) { inner.subheading("Fluido"); });
        std::size_t index = static_cast<std::size_t>(page);
        const std::array<NavEntry, 11>& navigation = page_navigation();
        std::vector<NavItem> items;
        items.reserve(navigation.size());
        for (const NavEntry& entry : navigation) {
            items.push_back(NavItem{entry.icon, entry.title});
        }
        if (nav_list(ui, &index, items)) {
            page = static_cast<Page>(index);
        }
        const Rect footer{
            vec2(ui.max_rect.min.x, ui.max_rect.max.y - 190.0f), ui.max_rect.max};
        ui.in_rect("footer", footer, [&](Ui& f) {
            f.spacing = 6.0f;
            f.separator();
            f.caption("Glass: clear to tinted");
            float tint = f.ctx->theme.glass_tint;
            if (f.slider(&tint, 0.0f, 1.0f).changed) {
                f.ctx->theme.glass_tint = tint;
            }
            f.caption("Appearance");
            const float width = f.available_width();
            Segmented appearance(&appearance_index, {"Auto", "Light", "Dark"});
            appearance.set_width(width);
            f.add(appearance);
            f.caption("Wallpaper");
            std::vector<std::string_view> names;
            names.reserve(wallpaper_count() + 1);
            for (std::size_t i = 0; i < wallpaper_count(); ++i) {
                names.push_back(WALLPAPERS[i].name);
            }
            if (wallpaper == wallpaper_count()) {
                names.push_back("Dropped image");
            }
            ComboBox combo(&wallpaper, names);
            combo.set_width(width);
            combo.show(f);
        });
    });
}

}  // namespace fluido::showcase
