// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "presentation.hpp"

#include "event_loop.hpp"

#include <utility>

namespace fluido::linux_host {

struct WindowPresentation::Impl {
    Runtime* runtime = nullptr;
    graphics::dawn_backend::WaylandTargetSession session;
    SurfaceId surface{};
};

WindowPresentation::WindowPresentation(WindowPresentation&& other) noexcept
    : impl_(std::move(other.impl_)),
      surface_(other.surface_),
      capabilities_(other.capabilities_),
      buffer_width_(other.buffer_width_),
      buffer_height_(other.buffer_height_),
      configured_(other.configured_) {
    other.surface_ = nullptr;
    other.buffer_width_ = 0;
    other.buffer_height_ = 0;
    other.configured_ = false;
}

WindowPresentation& WindowPresentation::operator=(
    WindowPresentation&& other) noexcept {
    if (this != &other) {
        this->~WindowPresentation();
        new (this) WindowPresentation(std::move(other));
    }
    return *this;
}

WindowPresentation::~WindowPresentation() = default;

Result<WindowPresentation> WindowPresentation::create(
    Runtime& runtime, NativeSurface& surface, bool opaque, SurfaceId id) {
    WindowPresentation created;
    created.impl_ = std::make_unique<Impl>();
    created.impl_->runtime = &runtime;
    created.impl_->surface = id;
    created.surface_ = &surface;

    Result<graphics::dawn_backend::WaylandTargetSession> session =
        graphics::dawn_backend::WaylandTargetSession::create(
            runtime.renderer(), surface.display()->get(), surface.surface(),
            opaque
                ? graphics::dawn_backend::WaylandTargetSession::Alpha::Opaque
                : graphics::dawn_backend::WaylandTargetSession::Alpha::
                      Premultiplied);
    if (!session.has_value()) {
        return std::unexpected(session.error());
    }
    created.impl_->session = std::move(*session);
    return created;
}

Result<void> WindowPresentation::apply_configure(Size logical,
                                                 std::uint32_t& epoch_out) {
    if (impl_ == nullptr || surface_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "apply_configure: the presentation adapter is not created"));
    }
    // The scale state of the surface (fractional or integer preferred)
    // resolves the buffer extent of the logical configure.
    const NativeSurface::ResolvedExtent extent =
        surface_->resolve_extent(logical);
    SurfaceMetrics metrics;
    metrics.logical = logical;
    metrics.pixels = PixelSize{extent.width, extent.height};
    metrics.scale = Scale{extent.scale};
    metrics.epoch = extent.epoch;

    Surface* target = impl_->runtime->find_surface(impl_->surface);
    if (target == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "apply_configure: the runtime surface identity is stale"));
    }
    const Result<void> resized = target->resize(metrics);
    if (!resized.has_value()) {
        return std::unexpected(resized.error());
    }
    epoch_out = metrics.epoch;

    if (buffer_width_ != extent.width || buffer_height_ != extent.height ||
        !configured_) {
        Result<WaylandTargetCapabilities> configured =
            impl_->session.configure(extent.width, extent.height);
        if (!configured.has_value()) {
            return std::unexpected(configured.error());
        }
        capabilities_ = *configured;
        buffer_width_ = extent.width;
        buffer_height_ = extent.height;
        configured_ = true;
    }
    return {};
}

Result<WindowPresentation::FrameOutcome> WindowPresentation::render_frame(
    bool force) {
    FrameOutcome outcome;
    if (impl_ == nullptr || surface_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "render_frame: the presentation adapter is not created"));
    }
    Surface* target = impl_->runtime->find_surface(impl_->surface);
    if (target == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "render_frame: the runtime surface identity is stale"));
    }
    if (!target->metrics().is_configured()) {
        outcome.idle = true; // unconfigured: nothing to present
        return outcome;
    }

    FrameRequest request;
    request.timestamp = monotonic_now();
    request.forced = force;
    Result<std::optional<Frame>> prepared = target->prepare_frame(request);
    if (!prepared.has_value()) {
        return std::unexpected(prepared.error());
    }
    if (!prepared->has_value()) {
        outcome.idle = true; // no work outstanding: no submission
        return outcome;
    }
    Frame& frame = **prepared;

    Result<RenderTarget> acquired = impl_->session.acquire();
    if (!acquired.has_value()) {
        (void)target->complete_frame(FrameCompletion{
            frame.token(), fluido::FrameOutcome::Outdated,
            acquired.error().message()});
        outcome.outdated = true;
        return outcome;
    }
    RenderOptions options;
    options.background = target->appearance().colors().canvas;
    Result<Submission> submitted =
        impl_->runtime->renderer().render(frame.render_frame(), *acquired,
                                          options);
    if (!submitted.has_value()) {
        (void)target->complete_frame(FrameCompletion{
            frame.token(), fluido::FrameOutcome::Failed,
            submitted.error().message()});
        return std::unexpected(submitted.error());
    }
    Result<graphics::dawn_backend::WaylandTargetSession::PresentOutcome>
        presented = impl_->session.present();
    if (!presented.has_value()) {
        (void)target->complete_frame(
            FrameCompletion{frame.token(), fluido::FrameOutcome::Failed,
                            presented.error().message()});
        return std::unexpected(presented.error());
    }
    if (presented->outdated) {
        // The compositor rejected the present (a resize raced the frame):
        // the frame completes Outdated and the damage survives.
        (void)target->complete_frame(
            FrameCompletion{frame.token(), fluido::FrameOutcome::Outdated,
                            "the compositor rejected the present"});
        outcome.outdated = true;
        return outcome;
    }
    (void)target->complete_frame(
        FrameCompletion{frame.token(), fluido::FrameOutcome::Submitted, ""});
    outcome.rendered = true;
    return outcome;
}

void WindowPresentation::arm_frame_callback() {
    if (surface_ != nullptr) {
        surface_->arm_frame_callback();
    }
}

} // namespace fluido::linux_host
