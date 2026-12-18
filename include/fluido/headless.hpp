// Port of headless.rs: an app host without a window, for tests and
// screenshots. It still needs a GPU. Time only moves when you call
// `Headless::step`.

#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <vector>

#include <fluido/app.hpp>
#include <fluido/context.hpp>
#include <fluido/input.hpp>

namespace fluido {

/// Runs an app without a window: scripted input, fixed time steps, pixels
/// back.
class Headless {
  public:
    /// Creates a host that renders `width` by `height` pixels at
    /// `pixels_per_point`. Returns an error message when no graphics
    /// adapter is available.
    static std::expected<Headless, std::string> make(
        std::uint32_t width, std::uint32_t height, float pixels_per_point);
    ~Headless();
    Headless(Headless&&) noexcept;
    Headless& operator=(Headless&&) noexcept;
    Headless(const Headless&) = delete;
    Headless& operator=(const Headless&) = delete;

    /// The window state, for reading what widgets did.
    Context ctx;
    /// Timings of the last frame.
    FrameInfo info;

    /// Returns the name and backend of the GPU in use.
    std::string describe() const;
    /// Advances time by `dt` seconds, runs one frame of `app` with `events`
    /// and renders it.
    void step(App& app, double dt, const std::vector<Event>& events);
    /// Runs frames of 1/60 second until nothing animates any more, for at
    /// most `max` seconds. Frames asked for later with
    /// `Context::request_repaint_after` count too, as long as they fall
    /// before the end.
    void settle(App& app, double max);
    /// Draws every frame in full when `on`, instead of only the part that
    /// changed. Use it to time how long a whole frame takes.
    void set_full_redraw(bool on);
    /// Draws the inside of large blurred glass at half resolution when `on`,
    /// the default. Turn it off to compare with a frame drawn at full
    /// resolution everywhere.
    void set_half_resolution(bool on);
    /// Returns `true` if the last frame was drawn only in part, because the
    /// rest did not change.
    bool last_frame_partial() const;
    /// Returns the pixels of the last frame, row by row, in RGBA order with
    /// 8 bits per channel.
    std::vector<std::uint8_t> pixels() const;

  private:
    Headless();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace fluido
