// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <utility>

#include <fluido/runtime/frame.hpp>

namespace fluido {

Frame::Frame(Frame&&) noexcept = default;
Frame& Frame::operator=(Frame&&) noexcept = default;
Frame::~Frame() = default;

Frame::Frame(std::uint64_t token, SurfaceId surface, std::uint32_t epoch,
             RenderFrame&& frame, const FrameSchedule& schedule)
    : token_(token),
      surface_(surface),
      metrics_epoch_(epoch),
      render_frame_(std::move(frame)),
      schedule_(schedule) {}

const RenderFrame& Frame::render_frame() const noexcept {
    return render_frame_;
}

} // namespace fluido
