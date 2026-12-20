// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private ui domain header: the surface's view tree (the designated
// runtime seam of ARCHITECTURE.txt section 10). The tree owns the root,
// assigns checked ViewIds to attached views, runs the deferred-mutation
// boundary, aggregates invalidation state and mediates the animation
// transaction recording of property changes.

#include <cstdint>
#include <memory>
#include <vector>

#include <fluido/animation/animation.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/ui/container.hpp>
#include <fluido/ui/view.hpp>

namespace fluido {

class Container;

// Pre-order subtree walk in paint/focus order (the ui traversal seam;
// children_ access is granted by Container).
template <class Visit>
void walk_views(View& view, const Visit& visit) {
    visit(view);
    if (Container* container = dynamic_cast<Container*>(&view)) {
        for (const std::unique_ptr<View>& child : container->children()) {
            if (child != nullptr) {
                walk_views(*child, visit);
            }
        }
    }
}

struct ViewTreeChange {
    AnimationTarget target{};
    AnimatedProperty property = AnimatedProperty::Value;
    double old_value = 0.0;
    double new_value = 0.0;
};

class ViewTree {
public:
    FLUIDO_API explicit ViewTree(Timeline* timeline = nullptr);
    FLUIDO_API ~ViewTree();

    ViewTree(const ViewTree&) = delete;
    ViewTree& operator=(const ViewTree&) = delete;

    // --- Root ownership -------------------------------------------------------
    FLUIDO_API void set_root(std::unique_ptr<View> root);
    FLUIDO_API View* root() noexcept { return root_.get(); }
    FLUIDO_API const View* root() const noexcept { return root_.get(); }
    FLUIDO_API std::unique_ptr<View> take_root();

    // --- Registry -------------------------------------------------------------
    FLUIDO_API View* find(ViewId id) noexcept;
    FLUIDO_API const View* find(ViewId id) const noexcept;
    FLUIDO_API std::size_t attached_count() const noexcept { return attached_; }

    // --- Deferred mutations ---------------------------------------------------
    // Requests arriving while a dispatch or traversal is running queue at
    // the tree and apply at end_deferral()/process_pending(); the child's
    // identity becomes unavailable the moment removal is requested.
    FLUIDO_API bool deferring() const noexcept { return defer_depth_ > 0; }
    FLUIDO_API void begin_deferral();
    FLUIDO_API void end_deferral();

    struct Mutation {
        enum class Kind {
            AddChild,
            RemoveChild,
        };
        Kind kind = Kind::AddChild;
        Container* parent = nullptr;
        std::unique_ptr<View> child;
        ViewId child_id{};
    };

    FLUIDO_API void defer_add(Container& parent, std::unique_ptr<View> child);
    FLUIDO_API void defer_remove(Container& parent, ViewId child);
    FLUIDO_API void process_pending();

    // The mutation boundary used by attached containers.
    FLUIDO_API void attach_now(Container& parent, std::unique_ptr<View> child);
    FLUIDO_API void remove_now(Container& parent, ViewId child);

    // --- Invalidation ----------------------------------------------------------
    FLUIDO_API void note_layout_invalidated() noexcept { layout_work_ = true; }
    FLUIDO_API void note_paint_invalidated() noexcept { paint_work_ = true; }
    FLUIDO_API void note_semantics_invalidated() noexcept { semantics_work_ = true; }
    FLUIDO_API bool has_layout_work() const noexcept { return layout_work_; }
    FLUIDO_API bool has_paint_work() const noexcept { return paint_work_; }
    FLUIDO_API bool has_semantics_work() const noexcept { return semantics_work_; }
    FLUIDO_API void clear_layout_work() noexcept { layout_work_ = false; }
    FLUIDO_API void clear_paint_work() noexcept { paint_work_ = false; }
    FLUIDO_API void clear_semantics_work() noexcept { semantics_work_ = false; }

    // --- Animation transaction recording ---------------------------------------
    // Beginning a transaction clears any stale recording; ending one
    // (the null transaction) preserves the recorded changes for the
    // registering caller, which consumes and clears them explicitly.
    void set_active_transaction(AnimationTransaction* transaction) noexcept {
        if (transaction != nullptr) {
            recorded_changes_.clear();
        }
        active_transaction_ = transaction;
    }
    AnimationTransaction* active_transaction() const noexcept {
        return active_transaction_;
    }
    Timeline* timeline() const noexcept { return timeline_; }
    void set_timeline(Timeline* timeline) noexcept { timeline_ = timeline; }

    // Records one property change the active transaction should animate;
    // old_value seeds the channel's initial presentation, new_value is
    // the committed model target.
    void note_property_change(const View& view, AnimatedProperty property,
                              double old_value, double new_value) {
        if (active_transaction_ == nullptr) {
            return;
        }
        recorded_changes_.push_back(ViewTreeChange{
            target_of(view), property, old_value, new_value});
    }

    // Invalidates the whole attached tree (metrics or appearance changes).
    FLUIDO_API void invalidate_all_layout();
    FLUIDO_API void invalidate_all_paint();
    const std::vector<ViewTreeChange>& recorded_changes() const noexcept {
        return recorded_changes_;
    }
    void clear_recorded_changes() noexcept { recorded_changes_.clear(); }

    // The owning surface's identity, stamped onto every attached view.
    FLUIDO_API void set_surface(SurfaceId id) noexcept;
    SurfaceId surface() const noexcept { return surface_; }

    // The checked animation target of an attached view: the identity of
    // the tree's ViewId (slot + generation), the one authoritative mapping
    // for transaction recording, timeline registration, presentation
    // evaluation and cancellation. The timeline is per-surface, so the
    // view's slot is unique within it; a stale generation is rejected by
    // the timeline.
    AnimationTarget target_of(const View& view) const noexcept {
        return AnimationTarget{
            static_cast<std::uint64_t>(view.id().slot()),
            view.id().generation()};
    }

    // --- Committed presentation geometry -------------------------------------
    // Local transform of a view inside its parent's space: the timeline
    // channel while the position animates, the model value otherwise. The
    // single authoritative evaluation shared by scene painting and input
    // hit testing (ARCHITECTURE.txt section 4.1).
    FLUIDO_API Transform effective_local_transform(
        const View& view) const noexcept;
    // Placement of a view in its parent's space: the arranged origin
    // composed with the effective local transform.
    FLUIDO_API Transform presentation_placement(
        const View& view) const noexcept;

    // --- Layout pass entry ------------------------------------------------------
    // Runs the full root layout under the constraints when layout work is
    // outstanding; idempotent when clean.
    FLUIDO_API void run_layout(const Constraints& constraints, LayoutDirection direction,
                    float scale, TextSystem* text,
                    const AppearanceSnapshot* appearance);
    // Clears the layout dirty flags after a completed pass.
    FLUIDO_API void settle_layout();

private:
    friend class Container;

    ViewId register_subtree(View& view, View* parent);
    void detach_subtree(View& view);
    void mark_pending_removal(View& view, bool pending);

    struct Slot {
        View* view = nullptr;
        std::uint32_t generation = 1;
    };

    std::vector<Slot> slots_;
    std::vector<std::uint32_t> free_slots_;
    std::size_t attached_ = 0;

    std::unique_ptr<View> root_;
    std::vector<Mutation> pending_;
    int defer_depth_ = 0;
    SurfaceId surface_{};

    bool layout_work_ = true;
    bool paint_work_ = true;
    bool semantics_work_ = true;

    Timeline* timeline_ = nullptr;
    AnimationTransaction* active_transaction_ = nullptr;
    std::vector<ViewTreeChange> recorded_changes_;
};

} // namespace fluido
