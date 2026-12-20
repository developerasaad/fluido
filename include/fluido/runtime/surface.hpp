// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include <fluido/accessibility/semantics.hpp>
#include <fluido/animation/animation.hpp>
#include <fluido/appearance/appearance.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/foundation/time.hpp>
#include <fluido/input/event.hpp>
#include <fluido/runtime/frame.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

class Runtime;
class View;

// Configured output metrics of one surface: the logical size, the actual
// pixel extent (the checked conversion at the scale), the validated
// scale and the monotonic metrics epoch that increments on every change.
struct SurfaceMetrics {
    Size logical{};
    PixelSize pixels{};
    Scale scale{1.0F};
    std::uint32_t epoch = 0;

    bool is_configured() const noexcept {
        return logical.is_valid() && !logical.is_empty() &&
               pixels.is_empty() == false && scale.is_valid();
    }
};

// Alpha policy of a surface's output (opaque composites over the render
// background; transparent outputs premultiplied content).
enum class SurfaceAlpha {
    Opaque,
    Transparent,
};

// Creation options of one surface: initial metrics or the unconfigured
// state (no render target until configured), the default appearance and
// the intended opacity policy.
struct SurfaceOptions {
    // Nullopt: unconfigured (a zero-size or unconfigured surface defers
    // presentation, ARCHITECTURE.txt section 4.2).
    std::optional<SurfaceMetrics> metrics;
    AppearancePreferences appearance{};
    SurfaceAlpha alpha = SurfaceAlpha::Opaque;
};

// One generic surface of the runtime (ARCHITECTURE.txt sections 3 and 5):
// owns the view tree, input router, focus scope, animation timeline and
// the per-surface layout and damage state; prepares immutable frames and
// completes them exactly once. All methods are owner-thread.
class Surface {
public:
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    FLUIDO_API ~Surface();

private:
    friend class Runtime;
    friend class HeadlessHost;
    Surface();
public:
    // --- View tree ----------------------------------------------------------
    FLUIDO_API Result<void> set_root(std::unique_ptr<View> root);
    FLUIDO_API View* root() noexcept;
    FLUIDO_API View* find_view(ViewId id) noexcept;

    // --- Metrics and appearance ----------------------------------------------
    FLUIDO_API Result<void> resize(SurfaceMetrics metrics);
    FLUIDO_API const SurfaceMetrics& metrics() const noexcept;
    FLUIDO_API const AppearanceSnapshot& appearance() const noexcept;
    FLUIDO_API Result<void> set_appearance(
        AppearancePreferences preferences);

    // --- Input -----------------------------------------------------------------
    FLUIDO_API void dispatch(const InputEvent& event);

    // --- Accessibility ------------------------------------------------------------
    // Routes one typed semantic action against the live tree: the target
    // must exist in the current committed snapshot, the action must be
    // in the node's supported action set, and the live view performs it
    // exactly once through its own action path (never through synthetic
    // pointer input).
    FLUIDO_API Result<void> dispatch_accessibility(
        const AccessibilityAction& action);

    // The last committed semantic snapshot of the surface (the immutable
    // value the runtime publishes; an empty root yields an empty
    // snapshot).
    FLUIDO_API const SemanticSnapshot& semantic_snapshot() const noexcept;

    // --- Animation ---------------------------------------------------------------
    // Groups the model changes of `changes` under one motion spec: the
    // mutations run immediately on the model; the recorded property
    // changes animate from the current presentation.
    FLUIDO_API Result<void> animate(const AnimationSpec& spec,
                                   std::function<void()> changes);

    // --- Frame lifecycle -----------------------------------------------------
    // Prepares a frame when work is outstanding (or the request forces
    // one); std::nullopt means idle: no frame, no GPU work.
    FLUIDO_API Result<std::optional<Frame>> prepare_frame(
        const FrameRequest& request);
    // Completes the outstanding prepared frame exactly once; only the
    // Submitted outcome advances the rendered scene generation, all other
    // outcomes preserve the damage for the next frame.
    FLUIDO_API Result<void> complete_frame(const FrameCompletion& completion);

    // --- Scheduling -----------------------------------------------------------
    FLUIDO_API FrameSchedule schedule() const noexcept;

    // --- Diagnostics -------------------------------------------------------------
    FLUIDO_API bool has_outstanding_frame() const noexcept;
    FLUIDO_API std::uint64_t rendered_scene_generation() const noexcept;

private:
    friend class Runtime;
    friend class HeadlessHost;
    // Runtime-side initialization: binds the shared services and the
    // surface identity.
    void attach(Runtime& runtime, SurfaceId id);
    // Runs the outstanding layout with the current metrics.
    void run_layout();
    // Builds the semantic snapshot of the committed tree, publishes it
    // through the host services (when installed) and commits it as the
    // surface's last semantic state.
    void publish_semantics();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido
