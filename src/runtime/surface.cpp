// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The surface implementation: the per-surface view tree, input routing,
// timeline, appearance resolution and the prepared-frame state machine
// (ARCHITECTURE.txt sections 3 and 5). One outstanding prepared frame at
// a time; every non-Submitted completion preserves the damage.

#include <fluido/runtime/surface.hpp>

#include <algorithm>
#include <utility>
#include <vector>

#include "editing_session.hpp"
#include "host_services.hpp"

#include "../ui/focus_scope.hpp"
#include "../ui/input_router.hpp"
#include "../ui/semantics_builder.hpp"
#include "../ui/tree.hpp"
#include "../ui/view_scene.hpp"

#include <fluido/runtime/runtime.hpp>

namespace fluido {

struct Surface::Impl {
    SurfaceId id{};
    TextSystem* text = nullptr; // the runtime's shared service
    Runtime* runtime = nullptr; // shared services and host services

    // View state and services.
    ViewTree tree;
    Timeline timeline;
    InputRouter router;
    FocusScope focus;
    EditingSession editing;

    // Appearance.
    AppearancePreferences preferences{};
    AppearanceSnapshot snapshot =
        AppearanceSnapshot::resolve(AppearancePreferences{}, 1);
    std::uint64_t appearance_generation = 1;

    // Metrics.
    SurfaceMetrics metrics{};
    SurfaceAlpha alpha = SurfaceAlpha::Opaque;

    // Frame lifecycle.
    struct Outstanding {
        std::uint64_t token = 0;
        std::uint32_t metrics_epoch = 0;
        std::uint64_t scene_generation = 0;
    };
    Outstanding outstanding;
    std::uint64_t next_token = 1;
    std::uint64_t rendered_scene_generation = 0;
    std::uint64_t prepared_scene_generation = 0;
    bool extent_changed = true;

    // The committed semantic state (ARCHITECTURE.txt section 3): the last
    // published snapshot and its generation.
    SemanticSnapshot last_semantics;
    std::uint64_t semantic_generation = 0;
    bool semantics_published = false;

    HostServices* host_services() {
        return runtime != nullptr
                   ? detail::HostServiceLink::services_of(*runtime)
                   : nullptr;
    }
};

Surface::Surface() : impl_(std::make_unique<Impl>()) {}

Surface::~Surface() {
    // Release the editing binding before the tree goes away: pending
    // clipboard transfers of this surface are cancelled with the sink.
    if (impl_->runtime != nullptr) {
        impl_->editing.deactivate();
    }
}

void Surface::attach(Runtime& runtime, SurfaceId id) {
    impl_->id = id;
    impl_->text = &runtime.text_system();
    impl_->runtime = &runtime;
    impl_->tree.set_surface(id);
    impl_->tree.set_timeline(&impl_->timeline);
    impl_->editing.set_context(impl_->tree, impl_->focus, runtime, id);
    impl_->preferences = runtime.options().appearance;
    impl_->snapshot = AppearanceSnapshot::resolve(
        impl_->preferences, impl_->appearance_generation);
}

Result<void> Surface::set_root(std::unique_ptr<View> root) {
    if (root == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Surface::set_root: the root view must not be null"));
    }
    impl_->tree.set_root(std::move(root));
    // A replaced root invalidates the focused identity and releases the
    // editing binding of the old tree.
    impl_->focus.validate(impl_->tree);
    impl_->editing.sync();
    return {};
}

View* Surface::root() noexcept { return impl_->tree.root(); }

View* Surface::find_view(ViewId id) noexcept { return impl_->tree.find(id); }

Result<void> Surface::resize(SurfaceMetrics metrics) {
    if (!metrics.is_configured()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Surface::resize: the metrics must be configured, nonzero and "
            "scale-consistent"));
    }
    const Result<PixelSize> converted =
        to_pixel_size(metrics.logical, metrics.scale);
    if (!converted.has_value() || *converted != metrics.pixels) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Surface::resize: pixel size must match the checked logical "
            "conversion at the scale"));
    }
    const std::uint32_t epoch = impl_->metrics.epoch;
    const bool changed = impl_->metrics.logical != metrics.logical ||
                         impl_->metrics.pixels != metrics.pixels ||
                         impl_->metrics.scale != metrics.scale;
    impl_->metrics = metrics;
    // The surface owns the monotonic metrics epoch (ARCHITECTURE.txt
    // section 4.3): the host-supplied field never resets it, an accepted
    // change mints the next generation and an unchanged update keeps the
    // current one.
    impl_->metrics.epoch = changed ? epoch + 1 : epoch;
    if (changed) {
        impl_->extent_changed = true;
        // Metrics changes relayout and repaint everything.
        impl_->tree.invalidate_all_layout();
        impl_->tree.process_pending();
    }
    return {};
}

const SurfaceMetrics& Surface::metrics() const noexcept {
    return impl_->metrics;
}

const AppearanceSnapshot& Surface::appearance() const noexcept {
    return impl_->snapshot;
}

Result<void> Surface::set_appearance(AppearancePreferences preferences) {
    if (!preferences.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Surface::set_appearance: invalid preference values"));
    }
    const AppearancePreferences previous = impl_->preferences;
    impl_->preferences = preferences;
    impl_->appearance_generation += 1;
    impl_->snapshot = AppearanceSnapshot::resolve(
        preferences, impl_->appearance_generation);
    // Text metrics, density or direction changes re-layout; color-only
    // changes re-paint (ARCHITECTURE.txt section 4.3).
    const bool layout_affecting =
        previous.text_scale != preferences.text_scale ||
        previous.density != preferences.density ||
        previous.direction != preferences.direction;
    if (layout_affecting) {
        impl_->tree.invalidate_all_layout();
    } else {
        impl_->tree.invalidate_all_paint();
    }
    impl_->tree.process_pending();
    return {};
}

void Surface::dispatch(const InputEvent& event) {
    // The router hit-tests the committed presentation: apply pending
    // mutations and any outstanding layout first.
    impl_->tree.process_pending();
    if (impl_->tree.has_layout_work()) {
        run_layout();
    }
    // The focused editable target consumes its keyboard commands first
    // (the basic keyboard input path; non-editing keys continue below).
    if (impl_->editing.try_key_event(event)) {
        return;
    }
    (void)impl_->router.dispatch(event, impl_->tree, impl_->focus);
    // Focus may have moved as a result of the dispatch: re-bind the
    // editing session and publish the new IME state.
    impl_->editing.sync();
}

Result<void> Surface::animate(const AnimationSpec& spec,
                              std::function<void()> changes) {
    if (!changes) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Surface::animate: the changes callable is required"));
    }
    AnimationTransaction transaction;
    transaction.set_default_spec(spec);
    impl_->tree.set_active_transaction(&transaction);
    changes();
    impl_->tree.set_active_transaction(nullptr);

    // Register channels from the recorded old model values (a running
    // channel keeps its presentation; the transaction retargets it).
    for (const ViewTreeChange& change : impl_->tree.recorded_changes()) {
        if (!impl_->timeline.is_animating(change.target, change.property)) {
            impl_->timeline.track(change.target, change.property,
                                  change.old_value);
        }
        transaction.change(change.target, change.property, change.new_value);
    }
    impl_->tree.clear_recorded_changes();
    const MotionReduction reduction =
        impl_->snapshot.motion() == MotionPreference::Reduced
            ? MotionReduction::Reduced
            : MotionReduction::None;
    transaction.commit(impl_->timeline, reduction);
    return {};
}

void Surface::run_layout() {
    const Size logical = impl_->metrics.logical;
    const Constraints constraints =
        Constraints::unbounded().narrowed(logical);
    impl_->tree.run_layout(constraints, impl_->snapshot.direction(),
                           impl_->metrics.scale.value, impl_->text,
                           &impl_->snapshot);
    impl_->tree.settle_layout();
    // Layout changes move geometry: recompute hover with the stationary
    // pointer (ARCHITECTURE.txt section 6.1).
    impl_->router.recompute_hover(impl_->tree);
}

Result<std::optional<Frame>> Surface::prepare_frame(
    const FrameRequest& request) {
    if (!impl_->metrics.is_configured()) {
        // An unconfigured or zero-size surface defers presentation.
        return std::optional<Frame>{};
    }
    if (impl_->outstanding.token != 0) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Surface::prepare_frame: one frame is already outstanding"));
    }
    impl_->tree.process_pending();

    // One monotonic time base: evaluate the timeline at the request time.
    impl_->timeline.advance(request.timestamp);
    const std::vector<AnimationCompletion> completions =
        impl_->timeline.take_completions();
    for (const AnimationCompletion& completion : completions) {
        impl_->timeline.untrack(completion.target, completion.property);
    }

    const bool animating = impl_->timeline.has_active_channels();
    // Channels settled by this evaluation complete with one more frame:
    // the settled final state must be rendered before the surface goes
    // idle (the animation stops after, not before, its final state).
    const bool settled_now = !completions.empty();
    const bool work = impl_->tree.has_layout_work() ||
                      impl_->tree.has_paint_work() || animating ||
                      settled_now;
    if (!work && !request.forced) {
        // Idle for rendering, but a semantics-only change still publishes
        // with no visual frame (ARCHITECTURE.txt section 6.3).
        if (impl_->tree.has_semantics_work()) {
            publish_semantics();
        }
        return std::optional<Frame>{}; // idle: prepare nothing
    }
    if (impl_->tree.has_layout_work()) {
        run_layout();
    }
    // The semantic snapshot of the committed presentation, published
    // together with the frame it belongs to.
    publish_semantics();

    const std::uint64_t prepared =
        impl_->prepared_scene_generation + 1;
    const bool full_damage =
        impl_->rendered_scene_generation == 0 || impl_->extent_changed;
    ViewSceneBuilder::Inputs inputs{
        impl_->tree,
        impl_->snapshot,
        impl_->text,
        impl_->metrics.scale.value,
        prepared,
        request.timestamp,
        impl_->metrics.logical,
        impl_->metrics.pixels,
        full_damage,
    };
    Result<RenderFrame> frame = ViewSceneBuilder::build(inputs);
    if (!frame.has_value()) {
        return std::unexpected(frame.error());
    }
    impl_->prepared_scene_generation = prepared;
    impl_->extent_changed = false;
    // The payload captured the current state; later invalidations mark
    // the next frame (nothing is lost).
    impl_->tree.clear_paint_work();

    FrameSchedule schedule;
    schedule.work_pending = impl_->timeline.has_active_channels() ||
                             impl_->tree.has_layout_work() ||
                             impl_->tree.has_paint_work();
    schedule.deadline = impl_->timeline.next_deadline();

    const std::uint64_t token = impl_->next_token++;
    impl_->outstanding.token = token;
    impl_->outstanding.metrics_epoch = impl_->metrics.epoch;
    impl_->outstanding.scene_generation = prepared;
    Frame result(token, impl_->id, impl_->metrics.epoch, std::move(*frame),
                 schedule);
    return std::optional<Frame>(std::move(result));
}

Result<void> Surface::complete_frame(const FrameCompletion& completion) {
    if (impl_->outstanding.token == 0) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Surface::complete_frame: no prepared frame is outstanding"));
    }
    if (completion.token != impl_->outstanding.token) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Surface::complete_frame: the token does not match the "
            "outstanding prepared frame"));
    }
    switch (completion.outcome) {
    case FrameOutcome::Submitted:
        if (impl_->outstanding.metrics_epoch == impl_->metrics.epoch) {
            impl_->rendered_scene_generation =
                impl_->outstanding.scene_generation;
            break;
        }
        // A submission completing after a metrics change was prepared
        // against the obsolete epoch: it is never the latest successfully
        // rendered scene (ARCHITECTURE.txt section 3).
        [[fallthrough]];
    case FrameOutcome::Skipped:
    case FrameOutcome::Outdated:
    case FrameOutcome::Failed:
        // The damage stays outstanding: the next preparation re-records
        // the whole scene (ARCHITECTURE.txt section 5.3).
        impl_->extent_changed = true;
        impl_->tree.invalidate_all_paint();
        break;
    }
    impl_->outstanding = Impl::Outstanding{};
    return {};
}

FrameSchedule Surface::schedule() const noexcept {
    FrameSchedule schedule;
    schedule.work_pending = impl_->tree.has_layout_work() ||
                            impl_->tree.has_paint_work() ||
                            impl_->timeline.has_active_channels();
    schedule.deadline = impl_->timeline.next_deadline();
    return schedule;
}

bool Surface::has_outstanding_frame() const noexcept {
    return impl_->outstanding.token != 0;
}

std::uint64_t Surface::rendered_scene_generation() const noexcept {
    return impl_->rendered_scene_generation;
}

void Surface::publish_semantics() {
    if (impl_->tree.has_semantics_work()) {
        impl_->tree.clear_semantics_work();
    }
    impl_->semantic_generation += 1;
    SemanticSnapshotBuilder::Inputs inputs{
        impl_->tree,
        impl_->id,
        impl_->semantic_generation,
        impl_->focus.focused_id(),
    };
    SemanticSnapshot snapshot = SemanticSnapshotBuilder::build(inputs);
    // Nothing to publish when nothing changed after the first committed
    // snapshot (the host would republish identical state).
    if (impl_->semantics_published && snapshot == impl_->last_semantics) {
        return;
    }
    const SemanticDelta delta =
        compute_semantic_delta(impl_->last_semantics, snapshot);
    impl_->last_semantics = std::move(snapshot);
    impl_->semantics_published = true;
    if (HostServices* services = impl_->host_services()) {
        services->publish_semantics(impl_->id, impl_->last_semantics, delta);
    }
}

Result<void> Surface::dispatch_accessibility(
    const AccessibilityAction& action) {
    if (!action.target.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Surface::dispatch_accessibility: the action target is "
            "required"));
    }
    // Checked against the live tree first: a destroyed view's identity is
    // never dispatched.
    impl_->tree.process_pending();
    View* view = impl_->tree.find(action.target.view());
    if (view == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "Surface::dispatch_accessibility: the target identity is "
            "stale"));
    }
    // Then against the current committed snapshot: the node must exist
    // and support the requested action.
    const SemanticNode* node = impl_->last_semantics.find(action.target);
    if (node == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "Surface::dispatch_accessibility: the target is not in the "
            "current semantic snapshot"));
    }
    if (std::find(node->actions.begin(), node->actions.end(),
                  action.action) == node->actions.end()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Surface::dispatch_accessibility: the node does not support "
            "the requested action"));
    }
    // The live view's own action path, executed exactly once.
    if (!view->on_accessibility_action(action)) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Surface::dispatch_accessibility: the view refused the "
            "action"));
    }
    // The action may have changed semantic state: publish it now.
    publish_semantics();
    return {};
}

const SemanticSnapshot& Surface::semantic_snapshot() const noexcept {
    return impl_->last_semantics;
}

} // namespace fluido
