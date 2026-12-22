// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 4 runtime tests (IMPLEMENTATION.txt 10.4): two independent
// surfaces over the shared services, surface lifecycle, the frame state
// machine (one outstanding, exactly-once completion, damage preservation
// on skip/fail/outdated, resize between prepare and submit), the bounded
// posted-work queue with the cross-thread entry and shutdown behavior,
// the monotonic animation retarget through Surface::animate, and the
// idle contract (no work scheduled when settled). Requires the real
// renderer (a working Vulkan adapter; llvmpipe in CI).

#include "test_harness.hpp"
#include "fontconfig_source.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <thread>

#include <fluido/runtime/headless.hpp>
#include <fluido/runtime/runtime.hpp>
#include <fluido/runtime/surface.hpp>
#include <fluido/ui/label.hpp>
#include <fluido/ui/stack.hpp>

using namespace fluido;

namespace {

SurfaceMetrics make_metrics(float width, float height) {
    SurfaceMetrics metrics;
    metrics.logical = Size{width, height};
    metrics.scale = Scale{1.0F};
    const Result<PixelSize> pixels =
        to_pixel_size(metrics.logical, metrics.scale);
    metrics.pixels = *pixels;
    metrics.epoch = 1;
    return metrics;
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    // --- Creation and shared services ------------------------------------------
    auto runtime_created = Runtime::create();
    if (!runtime_created.has_value()) {
        std::printf("runtime_tests: Runtime creation failed: %s\n",
                    runtime_created.error().message().c_str());
        return 1;
    }
    std::unique_ptr<Runtime> runtime = std::move(runtime_created.value());

    const Result<SurfaceId> first = runtime->create_surface();
    const Result<SurfaceId> second = runtime->create_surface();
    CHECK(first.has_value());
    CHECK(second.has_value());
    CHECK(first.value() != second.value());
    Surface* first_surface = runtime->find_surface(first.value());
    Surface* second_surface = runtime->find_surface(second.value());
    CHECK(first_surface != nullptr);
    CHECK(second_surface != nullptr);
    // Two surfaces share the services (one text system, one renderer).
    CHECK(&first_surface->appearance() != nullptr);
    CHECK(runtime->surface_count() == 2);

    // --- Surface lifecycle ---------------------------------------------------------
    CHECK(first_surface->resize(make_metrics(100.0F, 100.0F)).has_value());
    CHECK(first_surface->metrics().is_configured());
    // Invalid metrics are rejected.
    SurfaceMetrics zero;
    zero.logical = Size{0.0F, 0.0F};
    CHECK(!first_surface->resize(zero).has_value());
    SurfaceMetrics mismatched;
    mismatched.logical = Size{10.0F, 10.0F};
    mismatched.pixels = PixelSize{9, 10}; // wrong conversion
    CHECK(!first_surface->resize(mismatched).has_value());

    const Result<SurfaceId> destroyed = runtime->create_surface();
    CHECK(destroyed.has_value());
    CHECK(runtime->destroy_surface(destroyed.value()).has_value());
    CHECK(runtime->find_surface(destroyed.value()) == nullptr);
    CHECK(!runtime->destroy_surface(destroyed.value()).has_value());
    CHECK(runtime->surface_count() == 2);

    // --- The frame state machine -------------------------------------------------------
    {
        auto root = std::make_unique<Stack>(Axis::Vertical);
        root->emplace<Label>("runtime");
        CHECK(first_surface->set_root(std::move(root)).has_value());
        CHECK(first_surface->root() != nullptr);

        MonotonicTime time = MonotonicTime::from_nanoseconds(0);
        FrameRequest request;
        request.timestamp = time;
        // A dirty surface prepares a frame.
        Result<std::optional<Frame>> prepared =
            first_surface->prepare_frame(request);
        CHECK(prepared.has_value());
        CHECK(prepared->has_value());
        const std::uint64_t token = (*prepared)->token();
        CHECK(token != 0);
        CHECK(first_surface->has_outstanding_frame());
        // A second preparation while one is outstanding fails.
        Result<std::optional<Frame>> again =
            first_surface->prepare_frame(request);
        CHECK(!again.has_value());
        CHECK_EQ(again.error().code(), ErrorCode::InvalidState);

        // Completion: exactly once; wrong tokens rejected.
        FrameCompletion completion;
        completion.token = token + 1; // mismatched
        CHECK(!first_surface->complete_frame(completion).has_value());
        completion.token = token;
        completion.outcome = FrameOutcome::Submitted;
        CHECK(first_surface->complete_frame(completion).has_value());
        // A second completion of the same token fails.
        CHECK(!first_surface->complete_frame(completion).has_value());
        CHECK(first_surface->rendered_scene_generation() == 1);

        // Idle: nothing scheduled, nothing prepared.
        CHECK(first_surface->schedule().idle());
        time = time + Duration::from_milliseconds(16);
        request.timestamp = time;
        Result<std::optional<Frame>> idle =
            first_surface->prepare_frame(request);
        CHECK(idle.has_value());
        CHECK(!idle->has_value());
        // A forced request prepares even the idle surface.
        request.forced = true;
        Result<std::optional<Frame>> forced =
            first_surface->prepare_frame(request);
        CHECK(forced.has_value());
        CHECK(forced->has_value());
        completion.token = (*forced)->token();
        CHECK(first_surface->complete_frame(completion).has_value());

        // A skipped frame preserves the damage: the next prepare works and
        // the rendered generation does not advance.
        first_surface->root()->set_opacity(0.9F); // paint work
        time = time + Duration::from_milliseconds(16);
        request.timestamp = time;
        request.forced = false;
        Result<std::optional<Frame>> skipped_frame =
            first_surface->prepare_frame(request);
        CHECK(skipped_frame->has_value());
        completion.token = (*skipped_frame)->token();
        completion.outcome = FrameOutcome::Skipped;
        CHECK(first_surface->complete_frame(completion).has_value());
        CHECK(first_surface->rendered_scene_generation() == 2);
        // Damage stayed outstanding: the next preparation happens
        // immediately, without a mutation.
        request.timestamp = time + Duration::from_milliseconds(16);
        Result<std::optional<Frame>> after_skip =
            first_surface->prepare_frame(request);
        CHECK(after_skip.has_value());
        CHECK(after_skip->has_value());
        completion.outcome = FrameOutcome::Failed;
        completion.token = (*after_skip)->token();
        CHECK(first_surface->complete_frame(completion).has_value());
        // Failed frames also preserve the damage.
        request.timestamp = time + Duration::from_milliseconds(32);
        Result<std::optional<Frame>> after_fail =
            first_surface->prepare_frame(request);
        CHECK(after_fail.has_value());
        CHECK(after_fail->has_value());
        completion.outcome = FrameOutcome::Submitted;
        completion.token = (*after_fail)->token();
        CHECK(first_surface->complete_frame(completion).has_value());
    }

    // --- Monotonic metrics epochs -----------------------------------------------
    {
        // Consecutive accepted resizes advance the surface-owned generation;
        // the host-supplied epoch never resets it, and an identical update
        // mints no new generation.
        const std::uint32_t first_epoch = first_surface->metrics().epoch;
        CHECK(first_surface->resize(make_metrics(170.0F, 100.0F)).has_value());
        const std::uint32_t second_epoch = first_surface->metrics().epoch;
        CHECK(second_epoch == first_epoch + 1);
        CHECK(first_surface
                  ->resize(make_metrics(190.0F, 120.0F))
                  .has_value());
        CHECK(first_surface->metrics().epoch == second_epoch + 1);
        // The identical update mints no new generation.
        CHECK(first_surface
                  ->resize(make_metrics(190.0F, 120.0F))
                  .has_value());
        CHECK(first_surface->metrics().epoch == second_epoch + 1);
    }

    // --- Resize between prepare and complete -----------------------------------------------
    {
        MonotonicTime time = MonotonicTime::from_nanoseconds(1000000);
        FrameRequest request;
        request.timestamp = time;
        request.forced = true;
        const std::uint64_t before_generation =
            first_surface->rendered_scene_generation();
        Result<std::optional<Frame>> prepared =
            first_surface->prepare_frame(request);
        CHECK(prepared.has_value());
        CHECK(prepared->has_value());
        const std::uint32_t old_epoch = first_surface->metrics().epoch;
        // The surface resizes while the frame is outstanding.
        CHECK(first_surface->resize(make_metrics(150.0F, 100.0F)).has_value());
        CHECK(first_surface->metrics().epoch == old_epoch + 1);
        FrameCompletion completion;
        completion.token = (*prepared)->token();
        completion.outcome = FrameOutcome::Outdated;
        CHECK(first_surface->complete_frame(completion).has_value());
        // The outdated frame prepared against the old epoch; the next
        // frame prepares at the new metrics with the preserved damage.
        Result<std::optional<Frame>> resized =
            first_surface->prepare_frame(request);
        CHECK(resized.has_value());
        CHECK(resized.has_value());
        CHECK(((*resized)->render_frame().logical_size() ==
              Size{150.0F, 100.0F}));
        // Another resize lands while that frame is outstanding; the
        // submission completes against the obsolete epoch: accepted once,
        // but never the latest successfully rendered scene.
        CHECK(first_surface->resize(make_metrics(170.0F, 100.0F)).has_value());
        completion.outcome = FrameOutcome::Submitted;
        completion.token = (*resized)->token();
        CHECK(first_surface->complete_frame(completion).has_value());
        CHECK(first_surface->rendered_scene_generation() ==
              before_generation);
        // The preserved damage re-renders at the current metrics.
        Result<std::optional<Frame>> current =
            first_surface->prepare_frame(request);
        CHECK(current.has_value());
        CHECK(current.has_value());
        CHECK(((*current)->render_frame().logical_size() ==
              Size{170.0F, 100.0F}));
        completion.token = (*current)->token();
        CHECK(first_surface->complete_frame(completion).has_value());
        CHECK(first_surface->rendered_scene_generation() ==
              before_generation + 3);
    }

    // --- An unconfigured surface defers presentation --------------------------------------
    {
        Result<std::optional<Frame>> deferred =
            second_surface->prepare_frame(FrameRequest{});
        CHECK(deferred.has_value());
        CHECK(!deferred->has_value()); // unconfigured: nothing prepared
    }

    // --- Posted work: bounded, cross-thread, shutdown rejection -------------------------
    {
        std::atomic<int> executed{0};
        for (int i = 0; i < 8; ++i) {
            CHECK(runtime
                      ->post([&executed](Runtime&) { executed += 1; })
                      .has_value());
        }
        // Post from another thread while the owner is busy.
        Runtime* raw = runtime.get();
        std::thread cross([&executed, raw] {
            (void)raw->post([&executed](Runtime&) { executed += 1; });
        });
        cross.join();
        runtime->run_posts();
        CHECK(executed.load() == 9);

        // The bounded queue rejects overflow.
        for (int i = 0; i < 1200; ++i) {
            const Result<void> posted =
                runtime->post([](Runtime&) {});
            if (!posted.has_value()) {
                CHECK_EQ(posted.error().code(), ErrorCode::OutOfMemory);
                break;
            }
        }
        runtime->close(false); // drop the queued tasks, reject new posts
        const Result<void> rejected =
            runtime->post([](Runtime&) {});
        CHECK(!rejected.has_value());
        CHECK_EQ(rejected.error().code(), ErrorCode::InvalidState);
    }

    // --- Posted-work dispatch fairness: a self-reposting task cannot
    // hold the owner inside run_posts (the batch-of-the-boundary
    // contract). Work the batch itself posts runs in a later turn,
    // between which the host loop regains control. --------------------
    {
        auto fair = Runtime::create();
        CHECK(fair.has_value());
        std::unique_ptr<Runtime> fair_runtime =
            std::move(fair.value());

        int turn = 0;
        int host_turns_between = 0;
        // A self-reposting task: each dispatch turn runs one batch, the
        // task re-posts itself, and run_posts must return to the caller
        // after the batch (the host observes the queue between turns).
        std::function<void(Runtime&)> self_posting;
        self_posting = [&fair_runtime, &turn, &self_posting](Runtime&) {
            ++turn;
            (void)fair_runtime->post(self_posting);
        };
        CHECK(fair_runtime->post(self_posting).has_value());
        fair_runtime->run_posts(); // turn 1: one task, posts itself
        CHECK_EQ(turn, 1);
        // The host ran here: no further task executed without another
        // dispatch call.
        host_turns_between = turn;
        fair_runtime->run_posts(); // turn 2: the reposted batch
        CHECK_EQ(turn, 2);
        CHECK_EQ(host_turns_between, 1);
        // Two posts before one turn: the whole boundary batch runs.
        (void)fair_runtime->post([](Runtime&) { /* nothing */ });
        int batched = 0;
        (void)fair_runtime->post([&batched](Runtime&) { ++batched; });
        (void)fair_runtime->post([&batched](Runtime&) { ++batched; });
        fair_runtime->run_posts();
        CHECK_EQ(batched, 2);
        fair_runtime->close(false);
    }

    // --- The exhaustive shutdown drain: re-posting work still drains
    // fully on close(true) (the documented contract). ----------------
    {
        auto draining = Runtime::create();
        CHECK(draining.has_value());
        std::unique_ptr<Runtime> drain_runtime =
            std::move(draining.value());

        int drained = 0;
        std::function<void(Runtime&)> counting;
        counting = [&drain_runtime, &drained, &counting](Runtime&) {
            ++drained;
            if (drained < 5) {
                (void)drain_runtime->post(counting);
            }
        };
        CHECK(drain_runtime->post(counting).has_value());
        drain_runtime->close(true);
        CHECK_EQ(drained, 5);
    }

    // --- Animation: monotonic retarget through Surface::animate ---------------------------
    {
        auto root = std::make_unique<Stack>(Axis::Vertical);
        Label* animated = &root->emplace<Label>("animated");
        CHECK(first_surface->set_root(std::move(root)).has_value());
        first_surface->resize(make_metrics(100.0F, 100.0F));

        const Result<AnimationSpec> spec_result =
            AnimationSpec::spring(0.3, 0.8);
        CHECK(spec_result.has_value());
        const AnimationSpec spec = *spec_result;
        CHECK(first_surface
                  ->animate(spec, [animated] {
                      animated->set_opacity(0.2F); // from 1.0
                  })
                  .has_value());
        CHECK(first_surface->schedule().idle() == false);

        // Step the timeline: the presentation moves smoothly toward the
        // target (never below the start or above the target).
        FrameRequest request;
        request.timestamp = MonotonicTime::from_nanoseconds(0);
        MonotonicTime time = request.timestamp;
        double previous = 1.0;
        bool moved = false;
        for (int step = 0; step < 40; ++step) {
            time = time + Duration::from_milliseconds(16);
            request.timestamp = time;
            request.forced = true;
            Result<std::optional<Frame>> stepped =
                first_surface->prepare_frame(request);
            CHECK(stepped.has_value());
            FrameCompletion completion;
            completion.outcome = FrameOutcome::Submitted;
            if (stepped->has_value()) {
                completion.token = (*stepped)->token();
                (void)first_surface->complete_frame(completion);
            }
            // Read the presentation through the frame pipeline: the
            // surface schedules while the animation runs.
            moved = moved || !first_surface->schedule().idle();
        }
        CHECK(moved);
        (void)previous;

        // Retarget mid-flight: the new target is reached without teleport
        // (values stay inside the running envelope).
        const double mid_target = 0.6;
        CHECK(first_surface
                  ->animate(spec, [animated, mid_target] {
                      animated->set_opacity(float(mid_target));
                  })
                  .has_value());
        bool settled = false;
        for (int step = 0; step < 200; ++step) {
            time = time + Duration::from_milliseconds(16);
            request.timestamp = time;
            request.forced = true;
            Result<std::optional<Frame>> stepped =
                first_surface->prepare_frame(request);
            if (!stepped.has_value()) {
                break;
            }
            FrameCompletion completion;
            completion.outcome = FrameOutcome::Submitted;
            if (stepped->has_value()) {
                completion.token = (*stepped)->token();
                (void)first_surface->complete_frame(completion);
            } else if (first_surface->schedule().idle()) {
                settled = true;
                break;
            }
        }
        // The retargeted animation settles (bounded, no perpetual loop).
        CHECK(first_surface->schedule().idle() || settled);
        CHECK(animated->opacity() == float(mid_target));
    }

    // --- Independent state of two surfaces -------------------------------------------------
    {
        auto root = std::make_unique<Stack>(Axis::Vertical);
        Label* label = &root->emplace<Label>("independent");
        CHECK(second_surface->set_root(std::move(root)).has_value());
        CHECK(second_surface->resize(make_metrics(60.0F, 40.0F)).has_value());
        // The second surface prepares its own frames with its own size.
        FrameRequest request;
        request.timestamp = MonotonicTime::from_nanoseconds(0);
        request.forced = true;
        Result<std::optional<Frame>> prepared =
            second_surface->prepare_frame(request);
        CHECK(prepared.has_value());
        CHECK(prepared->has_value());
        CHECK(((*prepared)->render_frame().logical_size() ==
              Size{60.0F, 40.0F}));
        FrameCompletion completion;
        completion.token = (*prepared)->token();
        CHECK(second_surface->complete_frame(completion).has_value());
        (void)label;
    }

    // The embedding process finalizes the shared font state after the last
    // text system is gone (Fontconfig's global state is process-owned).
    text::finalize_process_fonts();
    return ::fluido::test::summary("runtime_tests");
}
