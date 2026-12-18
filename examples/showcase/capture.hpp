// Renders the showcase without a window: every page with timings
// (`--capture`), the pictures and clips of the preview folder (`--preview`)
// and motion as numbered frames (`--motion`). Widgets are found through the
// rectangles the pages mark, so the scripts keep working when the layout
// changes. Port of examples/showcase/src/capture.rs.

#pragma once

#include "pages.hpp"
#include "showcase.hpp"

#include <fluido/headless.hpp>
#include <fluido/input.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fluido::showcase {

/// Seconds of one headless frame.
inline constexpr double DT = 1.0 / 60.0;

/// Wallpapers by index into the WALLPAPERS list.
constexpr std::size_t DUNES = 0;
constexpr std::size_t PETALS = 1;
constexpr std::size_t AURORA = 2;
constexpr std::size_t RIBBONS = 3;
constexpr std::size_t GRID = 4;

/// The wallpaper each page is captured on.
std::size_t wallpaper_for(Page page);

/// The quality step of headless renders, from `--quality`. Set once before
/// the first Rig is made.
inline std::optional<Quality> capture_quality;

/// A headless showcase with helpers to drive it.
class Rig {
  public:
    /// Creates a host that renders `width` by `height` pixels at
    /// `pixels_per_point` and runs `setup` of the showcase.
    static std::expected<Rig, std::string> make(
        std::uint32_t width, std::uint32_t height, float pixels_per_point);

    Rig(Rig&&) noexcept;
    Rig& operator=(Rig&&) noexcept;
    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    Headless host;
    Showcase app;

    /// Runs one frame of 1/60 second with `events`.
    void step(const std::vector<Event>& events);
    /// Runs `frames` empty frames.
    void wait(std::size_t frames);
    /// Runs frames until nothing animates any more, for at most `seconds`.
    void settle(double seconds);
    /// Opens `page` on `wallpaper` with the pointer outside the window.
    void open(Page page, std::size_t wallpaper);
    /// Center of the marked widget.
    Vec2 mark(const char* name) const;
    /// Rectangle of the marked widget.
    Rect rect(const char* name) const;
    /// Where the thumb of the marked slider sits at `value`, from 0 to 1.
    Vec2 slider_point(const char* name, float value) const;
    void move_to(const Vec2& at);
    void press(const Vec2& at);
    void click(const Vec2& at);
    /// Moves the held pointer from `from` to `to` in `frames` eased steps.
    void drag(const Vec2& from, const Vec2& to, std::size_t frames);
    /// Scrolls the page until the marked widget is in the upper part of the
    /// window.
    void reveal(const char* name);
    /// Moves the pointer to `over` and scrolls by `amount`.
    void scroll(const Vec2& over, float amount);
    /// Writes the last frame as a PNG.
    std::expected<void, std::string> save(const std::string& path) const;
    /// Size of the captures, in pixels.
    std::pair<std::uint32_t, std::uint32_t> size() const;

  private:
    explicit Rig(Headless&& made);
};

/// Renders every page and a set of interactions to `dir`, and writes the
/// timings to `report.txt`.
std::expected<void, std::string> capture_pages(const std::string& dir);

/// Renders the pictures of the preview folder to `dir`, and the clips as
/// numbered frames in `dir/frames-NAME`, 30 per second. The rectangle to
/// crop each clip to, in pixels, is in `dir/crops.txt`.
std::expected<void, std::string> capture_preview(const std::string& dir);

/// Renders motion as numbered frames, 60 per second, in `dir/NAME/`: the
/// drops of the Lists page, button and tab presses in light and dark, and
/// the album view opening. Frame timings of the album go to
/// `dir/album.txt`.
std::expected<void, std::string> capture_motion(const std::string& dir);

}  // namespace fluido::showcase
