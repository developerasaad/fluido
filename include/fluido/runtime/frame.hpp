// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/foundation/time.hpp>
#include <fluido/graphics/render_frame.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// What the host asks one frame preparation for.
struct FrameRequest {
    MonotonicTime timestamp{};
    // A forced frame prepares even when the surface is idle (explicit
    // capture/refresh; ARCHITECTURE.txt section 5.3).
    bool forced = false;
};

// The completion outcome of one prepared frame
// (ARCHITECTURE.txt section 5.3): only Submitted advances the rendered
// scene; every other outcome preserves the dirty state for a later frame.
enum class FrameOutcome : std::uint8_t {
    Submitted,
    Skipped,
    Outdated,
    Failed,
};

struct FrameCompletion {
    std::uint64_t token = 0;
    FrameOutcome outcome = FrameOutcome::Submitted;
    std::string diagnostic;
};

// The host's schedule after one frame: pending work, or the earliest
// deadline any running animation needs evaluation at. An idle surface
// with no pending work and no deadline schedules nothing.
struct FrameSchedule {
    bool work_pending = false;
    std::optional<MonotonicTime> deadline{};

    bool idle() const noexcept {
        return !work_pending && !deadline.has_value();
    }
};

// A prepared frame: the move-only token of one immutable graphics
// payload plus its surface identity and schedule hints. The host renders
// render_frame() into a target it acquired, then completes the frame
// exactly once. A moved-from frame is invalid.
class Frame {
public:
    Frame() = default;
    FLUIDO_API Frame(Frame&&) noexcept;
    FLUIDO_API Frame& operator=(Frame&&) noexcept;
    FLUIDO_API ~Frame();

    bool is_valid() const noexcept { return token_ != 0; }

    // The immutable graphics payload of this frame.
    FLUIDO_API const RenderFrame& render_frame() const noexcept;

    std::uint64_t token() const noexcept { return token_; }
    SurfaceId surface() const noexcept { return surface_; }
    std::uint32_t metrics_epoch() const noexcept { return metrics_epoch_; }
    const FrameSchedule& schedule() const noexcept { return schedule_; }

private:
    friend class Surface;
    Frame(std::uint64_t token, SurfaceId surface, std::uint32_t epoch,
          RenderFrame&& frame, const FrameSchedule& schedule);

    std::uint64_t token_ = 0;
    SurfaceId surface_{};
    std::uint32_t metrics_epoch_ = 0;
    RenderFrame render_frame_;
    FrameSchedule schedule_{};
};

} // namespace fluido
