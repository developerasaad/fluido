// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <memory>

#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/error.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/foundation/time.hpp>
#include <fluido/graphics/renderer.hpp>
#include <fluido/input/event.hpp>
#include <fluido/runtime/runtime.hpp>
#include <fluido/runtime/surface.hpp>
#include <fluido/text/text_buffer.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// The deterministic headless host (ARCHITECTURE.txt section 5.3): generic
// runtime surfaces, offscreen targets acquired through the same renderer
// and the same frame contract, a fixed time step and scripted input. It
// runs without any Wayland connection; capture is the explicit readback
// of a rendered surface. Multiple surfaces share the runtime's services
// and keep independent state.
class HeadlessHost {
public:
    struct Options {
        // Deterministic frame step of the clock (default 60 Hz).
        Duration frame_step =
            Duration::from_seconds(1.0 / 60.0);
        // Offscreen target format of captures.
        TargetFormat format = TargetFormat::Rgba8SrgbEncoded;
    };

    // The no-argument form creates a default-configured host; the second
    // form takes both option sets explicitly (a nested aggregate cannot
    // serve as a defaulted parameter usefully).
    FLUIDO_API static Result<std::unique_ptr<HeadlessHost>> create();
    FLUIDO_API static Result<std::unique_ptr<HeadlessHost>> create(
        RuntimeOptions runtime_options, Options options);

    HeadlessHost(const HeadlessHost&) = delete;
    HeadlessHost& operator=(const HeadlessHost&) = delete;
    FLUIDO_API ~HeadlessHost();

private:
    HeadlessHost();

public:
    FLUIDO_API Runtime& runtime() noexcept;

    FLUIDO_API Result<SurfaceId> create_surface(
        const SurfaceOptions& options);
    FLUIDO_API Surface* find_surface(SurfaceId id) noexcept;
    FLUIDO_API Result<void> destroy_surface(SurfaceId id);

    // --- Deterministic clock ---------------------------------------------------
    FLUIDO_API MonotonicTime now() const noexcept;
    // Advances the clock by one frame step (or an explicit duration) and
    // evaluates the animation timeline of every surface.
    FLUIDO_API void advance_time(Duration step);
    FLUIDO_API Duration frame_step() const noexcept;

    // --- Scripted input ---------------------------------------------------------
    // Routes one typed event through the surface's dispatch path.
    FLUIDO_API void dispatch(SurfaceId surface, const InputEvent& event);

    // --- Host services driving -----------------------------------------------
    // The deterministic host's clipboard (an in-memory service of the
    // host process; the native wl_data_device integration is the later
    // native host's contract).
    FLUIDO_API void set_clipboard_text(std::string text);
    FLUIDO_API const std::string& clipboard_text() const noexcept;

    // Delivers one IME update (the text-input done-event order) to the
    // focused editing session of the surface; fails when the surface has
    // no focused editable target.
    FLUIDO_API Result<void> ime_update(
        SurfaceId surface, const TextBuffer::ImeUpdate& update);

    // The last IME state the surface's editing session published.
    FLUIDO_API bool ime_state_published(SurfaceId surface) const noexcept;
    FLUIDO_API bool last_ime_enabled(SurfaceId surface) const noexcept;
    FLUIDO_API TextBuffer::Purpose last_ime_purpose(
        SurfaceId surface) const noexcept;
    FLUIDO_API std::optional<Rect> last_ime_caret_rect(
        SurfaceId surface) const noexcept;
    FLUIDO_API std::optional<TextBuffer::Surrounding> last_ime_surrounding(
        SurfaceId surface) const;

    // How many semantic snapshots the host received from the surface
    // (including semantics-only publications with no visual frame).
    FLUIDO_API std::uint32_t semantic_publication_count(
        SurfaceId surface) const noexcept;

    // --- Frame stepping ---------------------------------------------------------
    // One frame of one surface: drains posts, advances the clock, prepares
    // a frame (idle surfaces prepare nothing unless `force`), renders it
    // into the offscreen target and completes it. True when a frame was
    // rendered.
    FLUIDO_API Result<bool> step_frame(SurfaceId surface, bool force = false);

    // Steps every surface once.
    FLUIDO_API Result<void> step_all_frames(bool force = false);

    // Steps until every surface is idle (no pending work and no running
    // animation) or `deadline` of clock time passes. True when settled.
    FLUIDO_API bool settle(Duration deadline);

    // --- Capture ------------------------------------------------------------------
    // Forces one frame of the surface and reads the rendered target back
    // (the explicit headless readback of the renderer).
    FLUIDO_API Result<CapturedImage> capture(SurfaceId surface);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido
