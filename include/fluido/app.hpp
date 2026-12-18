// Port of app.rs: the window host. Draws only when something changes; an
// idle window uses no CPU or GPU time.
//
// The host runs on SDL3. Events, the clipboard, the input method and the
// native window handle come through it; the accessibility adapters talk to
// the platform screen readers directly.

#pragma once

#include <chrono>
#include <expected>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/input.hpp>

namespace fluido {

class App;
class NativeWindow;

/// Timings of one frame, or the largest of several. See `FrameInfo`.
struct FrameTimes {
    /// Time in UI code and building the draw list, in milliseconds.
    float ui_ms = 0.0f;
    /// Time sending the frame to the GPU, in milliseconds.
    float encode_ms = 0.0f;
    /// GPU time in milliseconds, where the GPU can measure it. The GPU
    /// reports it a frame or two late.
    std::optional<float> gpu_ms;
    /// Time since the frame before, in milliseconds. 0 after an idle gap.
    float interval_ms = 0.0f;
};

/// Timings of recent frames, passed to `App::update`.
///
/// `ui_ms`, `encode_ms`, `interval_ms` and `gpu.gpu_ms` are smoothed over
/// many frames, which suits a readout. To find a hitch, look at `last`
/// and `peak`, or set the environment variable `FLUIDO_TRACE` to a file
/// name to have every frame written there (the reference calls it
/// `RUST_GLASS_TRACE`).
struct FrameInfo {
    /// Time spent in UI code and building the draw list, in milliseconds.
    float ui_ms = 0.0f;
    /// Time spent sending the frame to the GPU, in milliseconds.
    float encode_ms = 0.0f;
    /// What the renderer did.
    FrameStats gpu;
    /// Time between frames while animating, in milliseconds.
    float interval_ms = 0.0f;
    /// The last frame, not smoothed.
    FrameTimes last;
    /// The slowest values of the frames in the last two seconds.
    FrameTimes peak;
};

/// An image for the window and the task bar, in RGBA order with 8 bits per
/// channel.
struct WindowIcon {
    /// Width in pixels.
    std::uint32_t width = 0;
    /// Height in pixels.
    std::uint32_t height = 0;
    /// The pixels, row by row.
    std::vector<std::uint8_t> rgba;
};

/// Settings of the window opened by `run`.
struct Options {
    /// Window title.
    std::string title = "fluido";
    /// Initial size in points. The window is made smaller if the screen is.
    std::array<float, 2> size = {1180.0f, 780.0f};
    /// Smallest size in points.
    std::array<float, 2> min_size = {480.0f, 360.0f};
    /// Wait for the display refresh before showing a frame.
    bool vsync = true;
    /// Prefer the integrated GPU on machines with two.
    bool low_power = true;
    /// Show the window once the first frame is ready. With `false` the app
    /// starts hidden and shows it with `Context::show_window`.
    bool visible = true;
    /// Icon of the window and the task bar. Windows and X11 only.
    std::optional<WindowIcon> icon;
    /// The title bar follows `Theme::dark`: a dark title bar on a dark
    /// theme.
    bool title_bar_follows_theme = true;
    /// Title bar background for the light and the dark theme. Windows 11
    /// only; elsewhere the system draws the title bar.
    std::optional<std::array<Color, 2>> title_bar_colors;
};

/// The window the host opened, for platform calls of your own. It is given
/// to `App::window_created` before the window is shown.
class NativeWindow {
  public:
    NativeWindow();
    ~NativeWindow();
    NativeWindow(NativeWindow&&) noexcept;
    NativeWindow& operator=(NativeWindow&&) noexcept;
    NativeWindow(const NativeWindow&) = delete;
    NativeWindow& operator=(const NativeWindow&) = delete;

    /// The window of the SDL library the host runs on, `SDL_Window*`.
    void* sdl_window() const;
    /// The platform window: `HWND` on Windows, `NSWindow*` on macOS,
    /// `wl_surface*` on Wayland, the X11 `Window` on X11.
    void* native_handle() const;

  private:
    friend class Host;
    friend std::expected<void, std::string> run(Options options, App& app);
    struct Impl;
    explicit NativeWindow(std::unique_ptr<Impl> impl);
    /// (Internal) wraps the window of the host library.
    static NativeWindow wrap_host_window(void* window);
    std::unique_ptr<Impl> impl_;
};

/// Your application. `run` calls it to draw each frame.
class App {
  public:
    virtual ~App() = default;
    /// Called once, before the first frame. Load images here.
    virtual void setup(Context& ctx) { (void)ctx; }
    /// Describes the whole interface for this frame. Runs only when
    /// something changed or an animation is running.
    virtual void update(Context& ctx, const FrameInfo& info) = 0;
    /// Called when a file is dropped on the window.
    virtual void file_dropped(Context& ctx, const std::string& path) {
        (void)ctx;
        (void)path;
    }
    /// Called when the user closes the window. Return `false` to keep the
    /// app running, for example after hiding the window with
    /// `Context::hide_window` to keep it in the tray.
    virtual bool close_requested(Context& ctx) {
        (void)ctx;
        return true;
    }
    /// Called once with the window, after it is created and before it is
    /// shown. It gives the platform handle for calls Fluido does not make
    /// itself.
    virtual void window_created(NativeWindow& window) { (void)window; }
};

/// Opens a window and runs `app` until the window closes.
///
/// Returns an error message when the window or the GPU cannot be set up.
std::expected<void, std::string> run(Options options, App& app);

/// Runs one frame of UI code, again when sizes were guessed. The window host
/// and `Headless` call it for you.
void run_ui(
    Context& ctx,
    App& app,
    const FrameInfo& info,
    const Vec2& size,
    float ppp,
    double time,
    const std::vector<Event>& events);

/// The largest timings of the last two seconds.
class Peaks {
  public:
    FrameTimes add(double time, const FrameTimes& t);

  private:
    std::vector<std::pair<double, FrameTimes>> frames_;
};

}  // namespace fluido
