// The showcase application: the wallpaper, the page and the sidebar. Port of
// the Showcase app in examples/showcase/src/main.rs.

#pragma once

#include "image_io.hpp"
#include "pages.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace fluido::showcase {

/// The showcase application. Draws the wallpaper, the current page and the
/// sidebar with the appearance and wallpaper pickers.
class Showcase final : public App {
  public:
    Showcase();

    void setup(Context& ctx) override;
    void update(Context& ctx, const FrameInfo& info) override;
    void file_dropped(Context& ctx, const std::string& path) override;

    /// The page shown right of the sidebar.
    Page page;
    /// Index into `WALLPAPERS`, or `wallpaper_count()` for an image that was
    /// dropped on the window.
    std::size_t wallpaper;
    /// 0 follows the wallpaper, 1 is light, 2 is dark.
    std::size_t appearance_index;
    /// The covers of the Player page, added in `setup`.
    std::vector<ImageId> covers;
    /// State of every page, so it survives switching pages.
    PagesState pages;

    /// Light, dark, or following the wallpaper.
    enum class Appearance {
        Auto,
        Light,
        Dark,
    };

    Appearance appearance() const;

  private:
    /// Draws the wallpaper behind everything, covering the window.
    void draw_wallpaper(Context& ctx);
    void draw_sidebar(Context& ctx, const Rect& rect);

    std::optional<std::size_t> wallpaper_shown_;
    std::optional<ImageId> wallpaper_image_;
    float wallpaper_aspect_ = 1.5f;
    /// A picture dropped on the window, waiting to become the wallpaper.
    std::optional<DecodedImage> dropped_image_;
};

}  // namespace fluido::showcase
