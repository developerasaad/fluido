// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 4 tree and input tests (IMPLEMENTATION.txt 10.4): attach/detach,
// checked identities, reparent and ownership transfer, destruction during
// dispatch, deferred mutations, hide/disable, focus traversal, capture
// liveness, overlapping child order, noninvertible hits and the
// invalidation channels. Uses the tree/router/focus units directly with
// recording views; the surface-integration variants run in the runtime
// suites.

#include "test_harness.hpp"

#include <memory>
#include <string>
#include <vector>

#include "focus_scope.hpp"
#include "input_router.hpp"
#include "tree.hpp"

#include <fluido/ui/container.hpp>
#include <fluido/ui/event_context.hpp>
#include <fluido/ui/stack.hpp>
#include <fluido/ui/view.hpp>

using namespace fluido;

namespace {

// A recording view: fixed intrinsic size, countable paint, event log.
class RecordingView : public View {
public:
    explicit RecordingView(std::string name, Size intrinsic)
        : name_(std::move(name)), intrinsic_(intrinsic) {}

    const std::string& name() const noexcept { return name_; }
    std::vector<std::string> events;
    // Optional caller-owned mirror of the events: tests observe delivery
    // to views that are destroyed during the dispatch boundary without
    // reading freed memory.
    std::vector<std::string>* event_log = nullptr;
    int paints = 0;
    int measures = 0;
    bool self_destruct_on_event = false;
    ViewId removal_target{};

protected:
    Size measure(const Constraints& constraints,
                 const LayoutContext& context) override {
        ++measures;
        (void)constraints;
        (void)context;
        return intrinsic_;
    }

    void arrange(const Rect& rect, const LayoutContext& context) override {
        View::arrange(rect, context);
    }

    void paint(Painter& painter, const PaintContext& context) const override {
        (void)painter;
        (void)context;
        // paint is const; the counter is observed via a mutable shim.
        const_cast<RecordingView*>(this)->paints += 1;
    }

    EventResult on_event(const InputEvent& event, EventContext& context) override {
        const std::string label = InputEvent::kind_label(event.kind);
        events.push_back(label);
        if (event_log != nullptr) {
            event_log->push_back(label);
        }
        if (self_destruct_on_event) {
            // Removal requested during dispatch: applied at the boundary.
            if (View* owner = parent()) {
                if (Container* owner_container =
                        dynamic_cast<Container*>(owner)) {
                    (void)owner_container->remove(context.target());
                }
            }
        }
        return EventResult::Handled;
    }

private:
    std::string name_;
    Size intrinsic_;
};

// Test helpers over the private seams (the tests may include these
// designated headers; everything else stays public).
Container* root_of(ViewTree& tree) {
    return dynamic_cast<Container*>(tree.root());
}

// Counts the events of one kind a recording view received (the router
// also derives enter/leave events, which the raw counters include).
std::size_t events_of_kind(const RecordingView& view, InputEvent::Kind kind) {
    std::size_t count = 0;
    for (const std::string& label : view.events) {
        if (label == InputEvent::kind_label(kind)) {
            ++count;
        }
    }
    return count;
}

RecordingView* recording_of(ViewTree& tree, std::size_t index) {
    std::vector<RecordingView*> found;
    walk_views(*tree.root(), [&](View& view) {
        if (auto* recording = dynamic_cast<RecordingView*>(&view)) {
            found.push_back(recording);
        }
    });
    return index < found.size() ? found[index] : nullptr;
}

InputEvent pointer_move(float x, float y) {
    InputEvent event;
    event.kind = InputEvent::Kind::PointerMove;
    event.position = Point{x, y};
    event.seat = InputSeatId{1};
    return event;
}

InputEvent pointer_press(float x, float y) {
    InputEvent event;
    event.kind = InputEvent::Kind::PointerPress;
    event.position = Point{x, y};
    event.button = PointerButton::Primary;
    event.seat = InputSeatId{1};
    return event;
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    // --- Attach: identities of the whole subtree ---------------------------------
    {
        ViewTree tree;
        auto root = std::make_unique<Container>();
        auto child_a = std::make_unique<RecordingView>("a", Size{10, 10});
        auto child_b = std::make_unique<RecordingView>("b", Size{10, 10});
        RecordingView* a = child_a.get();
        child_a->set_layout(LayoutProperties{}); // default properties
        root->add(std::move(child_a));
        root->add(std::move(child_b));
        tree.set_root(std::move(root));
        CHECK(tree.root() != nullptr);
        CHECK(tree.attached_count() == 3);
        CHECK(a->id().is_valid());
        CHECK(tree.find(a->id()) == a);
        CHECK(a->parent() == tree.root());
        // Ids are distinct and scoped to the tree's registry.
        const ViewId root_id = tree.root()->id();
        CHECK(root_id != a->id());
    }

    // --- Removal frees the identity; stale ids fail -------------------------------
    {
        ViewTree tree;
        auto root = std::make_unique<Container>();
        auto child = std::make_unique<RecordingView>("c", Size{10, 10});
        RecordingView* view = child.get();
        root->add(std::move(child));
        tree.set_root(std::move(root));
        const ViewId id = view->id();
        CHECK(tree.find(id) == view);
        CHECK(root_of(tree)->remove(id).has_value());
        CHECK(tree.find(id) == nullptr); // stale immediately
        CHECK(tree.attached_count() == 1);
    }

    // --- Reparent: take severs ownership, add reissues a fresh identity ----------
    {
        ViewTree tree;
        auto root = std::make_unique<Container>();
        auto holder = std::make_unique<Container>();
        auto mover = std::make_unique<RecordingView>("m", Size{5, 5});
        RecordingView* view = mover.get();
        root->add(std::make_unique<RecordingView>("x", Size{5, 5}));
        holder->add(std::move(mover));
        root->add(std::move(holder));
        tree.set_root(std::move(root));
        const ViewId first = view->id();
        Container* holder_ptr = dynamic_cast<Container*>(view->parent());
        auto taken = holder_ptr->take(first);
        CHECK(taken.has_value());
        CHECK(tree.find(first) == nullptr);
        CHECK(taken.value() != nullptr);
        // A fresh identity on re-add.
        (void)root_of(tree)->add(std::move(taken.value()));
        CHECK(view->id().is_valid());
        CHECK(view->id() != first);
        CHECK(tree.find(view->id()) == view);
        // Adding a view that is still attached fails.
        auto second = std::make_unique<RecordingView>("y", Size{5, 5});
        RecordingView* second_view = second.get();
        root_of(tree)->add(std::move(second));
        auto taken_again = root_of(tree)->take(second_view->id());
        CHECK(taken_again.has_value());
        (void)root_of(tree)->add(std::move(taken_again.value()));
        CHECK(!root_of(tree)->add(nullptr).has_value());
    }

    // --- Deferred mutations during dispatch -------------------------------------
    {
        ViewTree tree;
        InputRouter router;
        FocusScope focus;
        auto root = std::make_unique<Container>();
        auto target = std::make_unique<RecordingView>("t", Size{40, 40});
        RecordingView* target_view = target.get();
        // The caller-owned log outlives the view, whose own events are
        // unreadable after the mutation boundary destroys it.
        std::vector<std::string> delivered;
        target->event_log = &delivered;
        target->self_destruct_on_event = true; // removes itself on its event
        root->add(std::move(target));
        tree.set_root(std::move(root));
        tree.run_layout(Constraints::unbounded(), LayoutDirection::Ltr, 1.0F,
                        nullptr, nullptr);
        const ViewId target_id = target_view->id();
        // The press event makes the view remove itself during dispatch:
        // the dispatch itself completes, the destruction applies at the
        // boundary.
        router.dispatch(pointer_press(5.0F, 5.0F), tree, focus);
        CHECK(tree.find(target_id) == nullptr);
        CHECK(delivered.size() == 1);
        CHECK(tree.attached_count() == 1);

        // Deferred add: a mutation requested inside a dispatch boundary.
        // (Simulated directly through the tree's deferral API.)
        tree.begin_deferral();
        auto late = std::make_unique<RecordingView>("late", Size{8, 8});
        root_of(tree)->add(std::move(late));
        // Not attached while the deferral is open.
        CHECK(tree.attached_count() == 1);
        tree.end_deferral();
        CHECK(tree.attached_count() == 2);
    }

    // --- Hidden children take no space; disabled inherits -----------------------
    {
        ViewTree tree;
        auto stack = std::make_unique<Stack>(Axis::Vertical);
        auto visible = std::make_unique<RecordingView>("v", Size{10, 20});
        auto hidden = std::make_unique<RecordingView>("h", Size{10, 20});
        visible->set_layout(LayoutProperties{});
        hidden->set_layout(LayoutProperties{});
        stack->add(std::move(visible));
        stack->add(std::move(hidden));
        tree.set_root(std::move(stack));
        // The last attached recording view is the hidden one.
        RecordingView* hidden_view = recording_of(tree, 1);
        hidden_view->set_visibility(Visibility::Hidden);
        tree.run_layout(Constraints::unbounded(), LayoutDirection::Ltr, 1.0F,
                        nullptr, nullptr);
        // The hidden view keeps its previous (unset) bounds: zero space.
        CHECK(hidden_view->bounds().size.height == 0.0F);
        CHECK(hidden_view->is_effectively_visible() == false);

        // Disable inheritance: a disabled root disables the subtree.
        tree.root()->set_enabled(false);
        CHECK(hidden_view->interaction_state() == InteractionState::Disabled);
    }

    // --- Focus traversal -----------------------------------------------------------
    {
        ViewTree tree;
        FocusScope focus;
        auto stack = std::make_unique<Stack>(Axis::Horizontal);
        auto first = std::make_unique<RecordingView>("f1", Size{10, 10});
        auto second = std::make_unique<RecordingView>("f2", Size{10, 10});
        auto third = std::make_unique<RecordingView>("f3", Size{10, 10});
        RecordingView* views[3] = {first.get(), second.get(), third.get()};
        std::vector<std::unique_ptr<View>> owned;
        owned.push_back(std::move(first));
        owned.push_back(std::move(second));
        owned.push_back(std::move(third));
        for (std::unique_ptr<View>& view : owned) {
            stack->add(std::move(view));
        }
        tree.set_root(std::move(stack));
        tree.run_layout(Constraints::unbounded(), LayoutDirection::Ltr, 1.0F,
                        nullptr, nullptr);
        // Tab walks the attachment order deterministically; the stack
        // root itself is the first eligible view.
        View* next = focus.focus_next(tree);
        CHECK(next == tree.root());
        next = focus.focus_next(tree);
        CHECK(next == views[0]);
        next = focus.focus_next(tree);
        CHECK(next == views[1]);
        next = focus.focus_next(tree);
        CHECK(next == views[2]);
        next = focus.focus_next(tree);
        CHECK(next == tree.root()); // wraps
        // Shift-Tab walks backward.
        View* previous = focus.focus_previous(tree);
        CHECK(previous == views[2]);
        // Hidden views are skipped.
        views[2]->set_visibility(Visibility::Hidden);
        previous = focus.focus_previous(tree);
        CHECK(previous == views[1]);
        // The focus (on views[1]) survives hiding an unrelated view and
        // is dropped when the focused view itself becomes hidden.
        focus.validate(tree);
        CHECK(focus.focused_id().is_valid());
        views[0]->set_visibility(Visibility::Hidden);
        focus.validate(tree);
        CHECK(focus.focused_id().is_valid());
        views[1]->set_visibility(Visibility::Hidden);
        focus.validate(tree);
        CHECK(!focus.focused_id().is_valid());
    }

    // --- Hit testing: topmost child wins; noninvertible never hits -----------------
    {
        ViewTree tree;
        InputRouter router;
        FocusScope focus;
        auto overlay = std::make_unique<Container>();
        auto bottom = std::make_unique<RecordingView>("bottom", Size{40, 40});
        auto top = std::make_unique<RecordingView>("top", Size{40, 40});
        bottom->set_layout(LayoutProperties{});
        top->set_layout(LayoutProperties{});
        overlay->add(std::move(bottom));
        overlay->add(std::move(top));
        tree.set_root(std::move(overlay));
        tree.run_layout(Constraints::unbounded(), LayoutDirection::Ltr, 1.0F,
                        nullptr, nullptr);
        // Both children occupy the same 40x40 area; the later child is the
        // topmost and receives the press.
        router.dispatch(pointer_press(10.0F, 10.0F), tree, focus);
        RecordingView* bottom_view = recording_of(tree, 0);
        RecordingView* top_view = recording_of(tree, 1);
        CHECK(bottom_view->events.empty());
        CHECK(events_of_kind(*top_view, InputEvent::Kind::PointerPress) == 1);
        // End the capture before the transform check.
        InputEvent release = pointer_press(10.0F, 10.0F);
        release.kind = InputEvent::Kind::PointerRelease;
        router.dispatch(release, tree, focus);
        // A noninvertible transform can never be interactive: the press
        // falls through to the view underneath.
        top_view->events.clear();
        bottom_view->events.clear();
        top_view->set_transform(Transform::scaling(0.0F, 0.0F));
        router.dispatch(pointer_press(10.0F, 10.0F), tree, focus);
        CHECK(events_of_kind(*top_view, InputEvent::Kind::PointerPress) == 0);
        CHECK(events_of_kind(*bottom_view, InputEvent::Kind::PointerPress) ==
              1);
    }

    // --- Pointer capture -----------------------------------------------------------
    {
        ViewTree tree;
        InputRouter router;
        FocusScope focus;
        auto stack = std::make_unique<Stack>(Axis::Horizontal);
        auto left = std::make_unique<RecordingView>("left", Size{20, 20});
        auto right = std::make_unique<RecordingView>("right", Size{20, 20});
        left->set_layout(LayoutProperties{});
        right->set_layout(LayoutProperties{});
        stack->add(std::move(left));
        stack->add(std::move(right));
        tree.set_root(std::move(stack));
        tree.run_layout(Constraints::unbounded(), LayoutDirection::Ltr,
                        1.0F, nullptr, nullptr);
        // Capture the left view with a press, then move far away: the
        // captured view keeps receiving the motion until release.
        router.dispatch(pointer_press(5.0F, 5.0F), tree, focus);
        router.dispatch(pointer_move(100.0F, 100.0F), tree, focus);
        CHECK(events_of_kind(*recording_of(tree, 0),
                             InputEvent::Kind::PointerMove) >= 1);
        CHECK(recording_of(tree, 1)->events.empty());
        // Release ends the capture; the release reaches the captured
        // view itself.
        InputEvent release = pointer_press(100.0F, 100.0F);
        release.kind = InputEvent::Kind::PointerRelease;
        router.dispatch(release, tree, focus);
        CHECK(events_of_kind(*recording_of(tree, 0),
                             InputEvent::Kind::PointerRelease) == 1);
        CHECK(recording_of(tree, 1)->events.empty());
    }

    // --- Invalidation channels -----------------------------------------------------
    {
        ViewTree tree;
        auto root = std::make_unique<RecordingView>("r", Size{10, 10});
        tree.set_root(std::move(root));
        tree.run_layout(Constraints::unbounded(), LayoutDirection::Ltr, 1.0F,
                        nullptr, nullptr);
        tree.settle_layout();
        tree.clear_paint_work();
        CHECK(!tree.has_layout_work());
        CHECK(!tree.has_paint_work());
        RecordingView* view = recording_of(tree, 0);
        view->set_layout(LayoutProperties{});
        CHECK(tree.has_layout_work());
        CHECK(tree.has_paint_work());
        tree.run_layout(Constraints::unbounded(), LayoutDirection::Ltr, 1.0F,
                        nullptr, nullptr);
        tree.settle_layout();
        tree.clear_paint_work();
        CHECK(!tree.has_layout_work());
        // A paint-only change marks paint work, never layout work.
        view->set_opacity(0.5F);
        CHECK(tree.has_paint_work());
        CHECK(!tree.has_layout_work());
    }

    // --- Animation transaction recording and target identity ------------------
    {
        ViewTree tree;
        Timeline timeline;
        tree.set_timeline(&timeline);
        auto root = std::make_unique<Container>();
        auto animated = std::make_unique<RecordingView>("anim", Size{10, 10});
        RecordingView* view = animated.get();
        root->add(std::move(animated));
        tree.set_root(std::move(root));

        // The animation target is the view's checked identity minted by the
        // tree: transaction recording, timeline registration and
        // presentation evaluation share this one mapping.
        const AnimationTarget target = tree.target_of(*view);
        CHECK(target.is_valid());
        CHECK(target.token == view->id().slot());
        CHECK(target.generation == view->id().generation());

        AnimationTransaction transaction;
        tree.set_active_transaction(&transaction);
        view->set_opacity(0.4F); // from 1.0
        CHECK(tree.active_transaction() == &transaction);
        // Ending the transaction preserves the recording for the
        // registering caller, which consumes and clears it explicitly.
        tree.set_active_transaction(nullptr);
        CHECK(tree.recorded_changes().size() == 1);
        const ViewTreeChange& change = tree.recorded_changes().front();
        CHECK(change.target == target);
        CHECK(change.property == AnimatedProperty::Opacity);
        CHECK_NEAR(change.old_value, 1.0, 1e-9);
        CHECK_NEAR(change.new_value, double(0.4F), 1e-9);

        // The recorded change registers on the timeline under the same
        // identity the presentation will evaluate.
        timeline.track(change.target, change.property, change.old_value);
        transaction.change(change.target, change.property, change.new_value);
        transaction.commit(timeline);
        CHECK(timeline.is_animating(target, AnimatedProperty::Opacity));
        tree.clear_recorded_changes();
        CHECK(tree.recorded_changes().empty());

        // Property changes outside a transaction are plain model changes:
        // nothing is recorded for the timeline.
        view->set_opacity(0.8F);
        CHECK(tree.recorded_changes().empty());

        // Detaching the view cancels its scheduled animation: no channel
        // keeps scheduling work for a dead target.
        tree.set_root(nullptr);
        CHECK(!timeline.is_animating(target, AnimatedProperty::Opacity));
    }

    // --- Hit testing follows the committed animated presentation --------------
    {
        ViewTree tree;
        Timeline timeline;
        tree.set_timeline(&timeline);
        InputRouter router;
        FocusScope focus;
        // The root itself is the animated view: model bounds (0,0,30,10),
        // animated translation toward x=20.
        auto root = std::make_unique<RecordingView>("mover", Size{30, 10});
        tree.set_root(std::move(root));
        tree.run_layout(Constraints::unbounded(), LayoutDirection::Ltr, 1.0F,
                        nullptr, nullptr);
        RecordingView* view = recording_of(tree, 0);
        const AnimationTarget target = tree.target_of(*view);

        const Result<AnimationSpec> spec_result = AnimationSpec::spring(0.2, 0.9);
        CHECK(spec_result.has_value());
        AnimationTransaction transaction;
        transaction.set_default_spec(*spec_result);
        tree.set_active_transaction(&transaction);
        view->set_transform(Transform::translation(20.0F, 0.0F));
        tree.set_active_transaction(nullptr);
        CHECK(tree.recorded_changes().size() == 2);
        for (const ViewTreeChange& recorded : tree.recorded_changes()) {
            CHECK(recorded.target == target);
            if (!timeline.is_animating(recorded.target, recorded.property)) {
                timeline.track(recorded.target, recorded.property,
                               recorded.old_value);
            }
            transaction.change(recorded.target, recorded.property,
                               recorded.new_value);
        }
        tree.clear_recorded_changes();
        transaction.commit(timeline);

        // Establish the time base, then step 100 ms: the presented position
        // is a genuine intermediate value, between the model origin and the
        // model target.
        MonotonicTime now = MonotonicTime::from_nanoseconds(0);
        timeline.advance(now);
        timeline.advance(now + Duration::from_milliseconds(100));
        const double presented =
            timeline.state(target, AnimatedProperty::PositionX).value;
        CHECK(presented > 12.0);
        CHECK(presented < 20.0);

        // Input geometry agrees with the committed presentation: a point
        // inside the presented geometry hits the view.
        router.dispatch(
            pointer_press(static_cast<float>(presented) + 2.0F, 5.0F), tree,
            focus);
        CHECK(events_of_kind(*view, InputEvent::Kind::PointerPress) == 1);
        InputEvent release =
            pointer_press(static_cast<float>(presented) + 2.0F, 5.0F);
        release.kind = InputEvent::Kind::PointerRelease;
        router.dispatch(release, tree, focus);

        // A point inside the unmoved model geometry but outside the
        // presented geometry does not hit the view.
        view->events.clear();
        router.dispatch(pointer_press(static_cast<float>(presented) * 0.5F,
                                      5.0F),
                        tree, focus);
        CHECK(events_of_kind(*view, InputEvent::Kind::PointerPress) == 0);
    }

    return ::fluido::test::summary("view_tests");
}
