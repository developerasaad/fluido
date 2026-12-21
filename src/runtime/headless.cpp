// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The headless host (ARCHITECTURE.txt section 5.3): a deterministic clock
// over a real Runtime, offscreen targets from the same renderer, scripted
// input and the explicit capture readback. No Wayland dependency.

#include <fluido/runtime/headless.hpp>

#include <unordered_map>
#include <utility>

#include "headless_services.hpp"
#include "host_services.hpp"

namespace fluido {

namespace {

constexpr std::size_t kMaxSettleSteps = 100000; // safety bound of settle()

} // namespace

struct HeadlessHost::Impl {
    Impl(RuntimeOptions runtime_options, Options host_options)
        : options(std::move(host_options)),
          runtime_created(Runtime::create(std::move(runtime_options))) {}

    Options options;
    // Declaration order matters: the deterministic host services must be
    // declared before the runtime so the runtime (and its surfaces) is
    // destroyed first; a surface's editing session still publishes its
    // disable-state through the services during its own destruction.
    HeadlessHostServices services;
    Result<std::unique_ptr<Runtime>> runtime_created;

    MonotonicTime clock{};

    struct SurfaceState {
        RenderTarget target; // acquired from the renderer, per surface
        SurfaceAlpha alpha = SurfaceAlpha::Opaque;
        Color background{};
    };
    std::unordered_map<SurfaceId, SurfaceState> surfaces;

    SurfaceState& ensure_state(SurfaceId id, SurfaceAlpha alpha,
                               const Color& background) {
        // Get-or-create: create_surface initializes the alpha policy and
        // background once; later steps (step_frame, capture) must read
        // them back, not overwrite the surface's declared policy - a
        // transparent surface keeps its premultiplied target.
        auto [it, inserted] = surfaces.try_emplace(id);
        if (inserted) {
            it->second.alpha = alpha;
            it->second.background = background;
        }
        return it->second;
    }

    Runtime* runtime() noexcept { return runtime_created.value().get(); }
};

HeadlessHost::HeadlessHost() = default;

HeadlessHost::~HeadlessHost() = default;

Result<std::unique_ptr<HeadlessHost>> HeadlessHost::create() {
    return create(RuntimeOptions{}, Options{});
}

Result<std::unique_ptr<HeadlessHost>> HeadlessHost::create(
    RuntimeOptions runtime_options, Options options) {
    auto host = std::unique_ptr<HeadlessHost>(new HeadlessHost());
    host->impl_ = std::make_unique<Impl>(std::move(runtime_options),
                                         std::move(options));
    if (!host->impl_->runtime_created.has_value()) {
        return std::unexpected(Error(
            host->impl_->runtime_created.error().code(),
            "HeadlessHost::create: the runtime failed: " +
                host->impl_->runtime_created.error().message()));
    }
    // The deterministic host is the runtime's host-services provider.
    detail::HostServiceLink::install(*host->impl_->runtime(),
                                     &host->impl_->services);
    return host;
}

Runtime& HeadlessHost::runtime() noexcept { return *impl_->runtime(); }

Result<SurfaceId> HeadlessHost::create_surface(
    const SurfaceOptions& options) {
    Result<SurfaceId> created = impl_->runtime()->create_surface();
    if (!created.has_value()) {
        return created;
    }
    Surface* surface = impl_->runtime()->find_surface(*created);
    if (surface == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "HeadlessHost::create_surface: the created surface vanished"));
    }
    if (options.metrics.has_value()) {
        const Result<void> resized = surface->resize(*options.metrics);
        if (!resized.has_value()) {
            (void)impl_->runtime()->destroy_surface(*created);
            return std::unexpected(resized.error());
        }
    }
    if (!options.appearance.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "HeadlessHost::create_surface: invalid appearance options"));
    }
    const Result<void> appearance =
        surface->set_appearance(options.appearance);
    if (!appearance.has_value()) {
        (void)impl_->runtime()->destroy_surface(*created);
        return std::unexpected(appearance.error());
    }
    impl_->ensure_state(*created, options.alpha,
                        surface->appearance().colors().canvas);
    return created;
}

Surface* HeadlessHost::find_surface(SurfaceId id) noexcept {
    return impl_->runtime()->find_surface(id);
}

Result<void> HeadlessHost::destroy_surface(SurfaceId id) {
    impl_->surfaces.erase(id);
    return impl_->runtime()->destroy_surface(id);
}

MonotonicTime HeadlessHost::now() const noexcept { return impl_->clock; }

void HeadlessHost::advance_time(Duration step) {
    impl_->clock = impl_->clock + step;
}

Duration HeadlessHost::frame_step() const noexcept {
    return impl_->options.frame_step;
}

void HeadlessHost::dispatch(SurfaceId surface, const InputEvent& event) {
    Surface* target = impl_->runtime()->find_surface(surface);
    if (target != nullptr) {
        target->dispatch(event);
    }
}

void HeadlessHost::set_clipboard_text(std::string text) {
    impl_->services.set_clipboard_text(std::move(text));
}

const std::string& HeadlessHost::clipboard_text() const noexcept {
    return impl_->services.clipboard_text();
}

Result<void> HeadlessHost::ime_update(
    SurfaceId surface, const TextBuffer::ImeUpdate& update) {
    return impl_->services.deliver_ime_update(surface, update);
}

bool HeadlessHost::ime_state_published(SurfaceId surface) const noexcept {
    return impl_->services.ime_state(surface).has_value();
}

bool HeadlessHost::last_ime_enabled(SurfaceId surface) const noexcept {
    const std::optional<ImeState>& state = impl_->services.ime_state(surface);
    return state.has_value() && state->enabled;
}

TextBuffer::Purpose HeadlessHost::last_ime_purpose(
    SurfaceId surface) const noexcept {
    const std::optional<ImeState>& state = impl_->services.ime_state(surface);
    return state.has_value() ? state->content_purpose
                             : TextBuffer::Purpose::Normal;
}

std::optional<Rect> HeadlessHost::last_ime_caret_rect(
    SurfaceId surface) const noexcept {
    const std::optional<ImeState>& state = impl_->services.ime_state(surface);
    if (!state.has_value() || !state->caret_rect_known) {
        return std::nullopt;
    }
    return state->caret_rect;
}

std::optional<TextBuffer::Surrounding> HeadlessHost::last_ime_surrounding(
    SurfaceId surface) const {
    const std::optional<ImeState>& state = impl_->services.ime_state(surface);
    return state.has_value() ? state->surrounding : std::nullopt;
}

std::uint32_t HeadlessHost::semantic_publication_count(
    SurfaceId surface) const noexcept {
    return impl_->services.semantic_publications(surface);
}

Result<bool> HeadlessHost::step_frame(SurfaceId surface_id, bool force) {
    // The safe boundary (drain boundary of step_frame). then
    // the host's pending clipboard transfers complete into the editing
    // session that requested them.
    impl_->runtime()->run_posts();
    impl_->services.drain();
    impl_->clock = impl_->clock + impl_->options.frame_step;

    Surface* surface = impl_->runtime()->find_surface(surface_id);
    if (surface == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "HeadlessHost::step_frame: the surface identity is stale"));
    }
    if (!surface->metrics().is_configured()) {
        return false; // unconfigured: nothing to present
    }

    FrameRequest request;
    request.timestamp = impl_->clock;
    request.forced = force;
    Result<std::optional<Frame>> prepared = surface->prepare_frame(request);
    if (!prepared.has_value()) {
        return std::unexpected(prepared.error());
    }
    if (!prepared->has_value()) {
        return false; // idle
    }
    Frame& frame = **prepared;

    // The offscreen target lease: acquired at the frame's extent, replaced
    // when the surface resizes (never a zero-size texture).
    Impl::SurfaceState& state =
        impl_->ensure_state(surface_id, SurfaceAlpha::Opaque,
                            surface->appearance().colors().canvas);
    if (!state.target.is_valid() ||
        state.target.metadata().extent != frame.render_frame().pixel_size()) {
        TargetDescriptor descriptor;
        descriptor.extent = frame.render_frame().pixel_size();
        descriptor.format = impl_->options.format;
        descriptor.alpha = state.alpha == SurfaceAlpha::Opaque
                                ? TargetAlpha::Opaque
                                : TargetAlpha::Premultiplied;
        Result<RenderTarget> target =
            impl_->runtime()->renderer().create_target(descriptor);
        if (!target.has_value()) {
            (void)surface->complete_frame(
                FrameCompletion{frame.token(), FrameOutcome::Failed,
                                 target.error().message()});
            return std::unexpected(target.error());
        }
        state.target = std::move(*target);
    }

    RenderOptions render_options;
    render_options.background = surface->appearance().colors().canvas;
    Result<Submission> submitted = impl_->runtime()->renderer().render(
        frame.render_frame(), state.target, render_options);
    if (!submitted.has_value()) {
        (void)surface->complete_frame(
            FrameCompletion{frame.token(), FrameOutcome::Failed,
                             submitted.error().message()});
        return std::unexpected(submitted.error());
    }
    (void)surface->complete_frame(
        FrameCompletion{frame.token(), FrameOutcome::Submitted, ""});
    return true;
}

Result<void> HeadlessHost::step_all_frames(bool force) {
    // The registry exposes no id iteration by design; the host steps the
    // surfaces it created.
    for (const auto& [id, state] : impl_->surfaces) {
        (void)state;
        const Result<bool> stepped = step_frame(id, force);
        if (!stepped.has_value()) {
            return std::unexpected(stepped.error());
        }
    }
    return {};
}

bool HeadlessHost::settle(Duration deadline) {
    for (std::size_t steps = 0; steps < kMaxSettleSteps; ++steps) {
        (void)step_all_frames();
        bool idle = true;
        for (const auto& [id, state] : impl_->surfaces) {
            (void)state;
            const Surface* surface = impl_->runtime()->find_surface(id);
            if (surface == nullptr) {
                continue;
            }
            if (!surface->schedule().idle()) {
                idle = false;
            }
        }
        if (idle) {
            return true;
        }
        const Duration elapsed = impl_->clock - MonotonicTime{};
        if (elapsed > deadline) {
            return false;
        }
    }
    return false;
}

Result<CapturedImage> HeadlessHost::capture(SurfaceId surface_id) {
    // Explicit forced frame plus the renderer's blocking readback.
    const Result<bool> stepped = step_frame(surface_id, /*force=*/true);
    if (!stepped.has_value()) {
        return std::unexpected(stepped.error());
    }
    const auto state = impl_->surfaces.find(surface_id);
    if (state == impl_->surfaces.end() || !state->second.target.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "HeadlessHost::capture: no offscreen target for the surface"));
    }
    return impl_->runtime()->renderer().read_pixels(state->second.target);
}

} // namespace fluido
