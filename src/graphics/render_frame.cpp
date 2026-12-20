// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/graphics/render_frame.hpp>

#include "display_list.hpp"

#include <utility>

namespace fluido {

struct RenderFrame::Impl {
    DisplayList list;
    RenderFrameInfo info;
};

RenderFrame::RenderFrame() = default;
RenderFrame::RenderFrame(RenderFrame&&) noexcept = default;
RenderFrame& RenderFrame::operator=(RenderFrame&&) noexcept = default;
RenderFrame::~RenderFrame() = default;

RenderFrame RenderFrame::recorded(DisplayList&& list,
                                  const RenderFrameInfo& info) {
    RenderFrame frame;
    frame.impl_ = std::make_unique<Impl>();
    frame.impl_->list = std::move(list);
    frame.impl_->info = info;
    return frame;
}

SurfaceId RenderFrame::surface() const noexcept {
    return impl_ ? impl_->info.surface : SurfaceId{};
}

std::uint64_t RenderFrame::scene_generation() const noexcept {
    return impl_ ? impl_->info.scene_generation : 0;
}

MonotonicTime RenderFrame::timestamp() const noexcept {
    return impl_ ? impl_->info.timestamp : MonotonicTime{};
}

Size RenderFrame::logical_size() const noexcept {
    return impl_ ? impl_->info.logical_size : Size{};
}

PixelSize RenderFrame::pixel_size() const noexcept {
    return impl_ ? impl_->info.pixel_size : PixelSize{};
}

Scale RenderFrame::scale() const noexcept {
    return impl_ ? impl_->info.scale : Scale{};
}

bool RenderFrame::full_damage() const noexcept {
    return impl_ ? impl_->info.full_damage : true;
}

TextSystem* RenderFrame::text_system() const noexcept {
    return impl_ ? impl_->info.text_system : nullptr;
}

const DisplayList& RenderFrame::display_list() const noexcept {
    static const DisplayList kEmpty;
    return impl_ ? impl_->list : kEmpty;
}

} // namespace fluido
