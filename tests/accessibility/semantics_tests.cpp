// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 5 semantic model tests (IMPLEMENTATION.txt 11.3): the immutable
// snapshot derivation from a real view tree (pre-order reading order,
// stable checked identities, derived states, hidden/decorative policy,
// presentation bounds), the delta computation and the typed action
// contracts. The live-tree action dispatch and the host-services
// publication are exercised by tests/runtime/editing_tests.cpp.

#include "test_harness.hpp"

#include <memory>
#include <string>
#include <utility>

#include "focus_scope.hpp"
#include "semantics_builder.hpp"
#include "tree.hpp"

#include <fluido/accessibility/semantics.hpp>
#include <fluido/ui/container.hpp>
#include <fluido/ui/label.hpp>
#include <fluido/ui/stack.hpp>

using namespace fluido;

namespace {

// A test view with explicit semantics: one node carrying a typed action
// and a value (the smallest semantic consumer fixture).
class ActionView final : public View {
public:
    ActionView(std::string name, double value)
        : name_(std::move(name)), value_(value) {
        AccessibilityProperties properties;
        properties.role = SemanticRole::Button;
        properties.name = name_;
        set_accessibility(properties);
    }

    double value() const noexcept { return value_; }
    int activations() const noexcept { return activations_; }

    bool on_accessibility_action(const AccessibilityAction& action) override {
        if (action.action != SemanticActionId::Activate) {
            return false; // unsupported actions are honestly unperformed
        }
        activations_ += 1;
        value_ += 1.0; // the action's effect on the live state
        invalidate_accessibility();
        return true;
    }

protected:
    Size measure(const Constraints& constraints, const LayoutContext&)
        override {
        return Size{std::min(constraints.maximum.width, 40.0F), 20.0F};
    }
    void paint(Painter&, const PaintContext&) const override {}

    void describe_accessibility(AccessibilityBuilder& builder) const
        override {
        SemanticDraft draft;
        draft.role = SemanticRole::Button;
        draft.name = name_;
        draft.value = value_;
        draft.actions.push_back(SemanticActionId::Activate);
        builder.add_node(std::move(draft));
    }

private:
    std::string name_;
    double value_ = 0.0;
    int activations_ = 0;
};

struct Fixture {
    ViewTree tree;
    FocusScope focus;
    Stack* root = nullptr;
    Label* title = nullptr;
    ActionView* action = nullptr;
    Label* note = nullptr;

    Fixture() {
        auto owned = std::make_unique<Stack>(Axis::Vertical);
        root = owned.get();
        root->set_padding(Insets{10.0F, 10.0F, 10.0F, 10.0F});
        title = &root->emplace<Label>("Title");
        action = &root->emplace<ActionView>("Run", 0.5);
        note = &root->emplace<Label>("Note");
        tree.set_root(std::move(owned));
        const Constraints constraints = Constraints::unbounded().narrowed(
            Size{100.0F, 300.0F});
        tree.run_layout(constraints, LayoutDirection::Ltr, 1.0F, nullptr,
                        nullptr);
        tree.settle_layout();
    }

    SemanticSnapshot snapshot(std::uint64_t generation = 1) {
        SemanticSnapshotBuilder::Inputs inputs{tree, SurfaceId{1, 1},
                                               generation, focus.focused_id()};
        return SemanticSnapshotBuilder::build(inputs);
    }
};

} // namespace

void test_snapshot_structure() {
    Fixture fixture;
    const SemanticSnapshot snapshot = fixture.snapshot();

    // Pre-order reading order: the labels' Text nodes and the action's
    // Button node; the plain Stack itself contributes nothing.
    CHECK(snapshot.node_count() >= 3);
    const SemanticNode* title = snapshot.find(SemanticId{
        fixture.title->id().slot(), fixture.title->id().generation(), 0});
    const SemanticNode* action = snapshot.find(SemanticId{
        fixture.action->id().slot(), fixture.action->id().generation(), 0});
    const SemanticNode* note = snapshot.find(SemanticId{
        fixture.note->id().slot(), fixture.note->id().generation(), 0});
    CHECK(title != nullptr);
    CHECK(action != nullptr);
    CHECK(note != nullptr);
    if (title != nullptr) {
        CHECK(title->role == SemanticRole::Text);
        CHECK_EQ(title->name, std::string("Title"));
        CHECK(title->states.has(SemanticState::Enabled));
        CHECK(!title->states.has(SemanticState::Disabled));
        CHECK(title->states.has(SemanticState::Focusable));
        // Presentation bounds: the arranged rect in the padded stack.
        CHECK(title->bounds.origin.x >= 10.0F);
        CHECK(title->bounds.size.width > 0.0F);
    }
    if (action != nullptr) {
        CHECK(action->role == SemanticRole::Button);
        CHECK_EQ(action->name, std::string("Run"));
        CHECK_NEAR(*action->value, 0.5, 1e-9);
        CHECK(action->actions.size() == 1);
        // The action's node nests under the same parent as the labels.
        if (title != nullptr) {
            CHECK(action->parent == title->parent);
        }
    }

    // Checked lookup of an unknown id finds nothing.
    CHECK(snapshot.find(SemanticId{9999, 1, 0}) == nullptr);
}

void test_stable_identity_and_generation() {
    Fixture fixture;
    const SemanticSnapshot first = fixture.snapshot(1);
    const SemanticSnapshot second = fixture.snapshot(2);
    // Rebuilding keeps identities stable (same slot/generation).
    CHECK(second.node_count() == first.node_count());
    for (const SemanticNode& node : first.nodes()) {
        CHECK(second.find(node.id) != nullptr);
    }
    // Identical content: equality ignores the generation.
    CHECK(first == second);
    const SemanticDelta unchanged = compute_semantic_delta(first, second);
    CHECK(unchanged.empty());
}

void test_content_change_delta() {
    Fixture fixture;
    const SemanticSnapshot before = fixture.snapshot(1);
    const SemanticId title_id{fixture.title->id().slot(),
                              fixture.title->id().generation(), 0};
    fixture.title->set_text("Renamed");
    const SemanticSnapshot after = fixture.snapshot(2);
    const SemanticDelta delta = compute_semantic_delta(before, after);
    CHECK(delta.removed.empty());
    CHECK(delta.added.empty());
    CHECK(delta.changed.size() == 1);
    CHECK(!delta.changed.empty() && delta.changed[0] == title_id);
    if (const SemanticNode* renamed = after.find(title_id)) {
        CHECK_EQ(renamed->name, std::string("Renamed"));
        CHECK_EQ(renamed->value_text, std::string("Renamed"));
    }
}

void test_focus_states() {
    Fixture fixture;
    const bool focused =
        fixture.focus.set_focus(fixture.tree, fixture.action->id())
            .has_value();
    CHECK(focused);
    const SemanticSnapshot snapshot = fixture.snapshot(1);
    CHECK(snapshot.focused_id().has_value());
    if (snapshot.focused_id().has_value()) {
        CHECK(snapshot.focused_id()->view() == fixture.action->id());
    }
    const SemanticNode* action =
        snapshot.find(SemanticId{fixture.action->id().slot(),
                                 fixture.action->id().generation(), 0});
    CHECK(action != nullptr);
    if (action != nullptr) {
        CHECK(action->states.has(SemanticState::Focused));
    }
    const SemanticNode* title =
        snapshot.find(SemanticId{fixture.title->id().slot(),
                                 fixture.title->id().generation(), 0});
    if (title != nullptr) {
        CHECK(!title->states.has(SemanticState::Focused));
    }
}

void test_hidden_and_disabled() {
    Fixture fixture;
    const SemanticSnapshot before = fixture.snapshot(1);
    const SemanticId note_id{fixture.note->id().slot(),
                             fixture.note->id().generation(), 0};
    // Hidden leaves the semantic tree.
    fixture.note->set_visibility(Visibility::Hidden);
    SemanticSnapshot hidden = fixture.snapshot(2);
    CHECK(hidden.find(note_id) == nullptr);
    const SemanticDelta removed_delta =
        compute_semantic_delta(before, hidden);
    CHECK(removed_delta.removed.size() == 1);
    CHECK(!removed_delta.removed.empty() && removed_delta.removed[0] ==
                                              note_id);

    // Reserved is equally excluded (not painted, not semantic).
    fixture.note->set_visibility(Visibility::Visible);
    fixture.note->set_visibility(Visibility::Reserved);
    SemanticSnapshot reserved = fixture.snapshot(3);
    CHECK(reserved.find(note_id) == nullptr);

    // Disabled is a semantic state, not an exclusion.
    fixture.note->set_visibility(Visibility::Visible);
    fixture.note->set_enabled(false);
    SemanticSnapshot disabled = fixture.snapshot(4);
    const SemanticNode* node = disabled.find(note_id);
    CHECK(node != nullptr);
    if (node != nullptr) {
        CHECK(node->states.has(SemanticState::Disabled));
        CHECK(!node->states.has(SemanticState::Enabled));
    }
}

void test_decorative_exclusion() {
    Fixture fixture;
    // A decorative view contributes no node; children stay reachable.
    AccessibilityProperties decorative;
    decorative.decorative = true;
    auto owned = std::make_unique<Label>("Hidden meaning");
    Label* child = owned.get();
    auto* container = &fixture.root->emplace<Container>();
    container->set_accessibility(decorative);
    container->add(std::move(owned));
    const Constraints constraints =
        Constraints::unbounded().narrowed(Size{100.0F, 300.0F});
    fixture.tree.run_layout(constraints, LayoutDirection::Ltr, 1.0F,
                           nullptr, nullptr);
    fixture.tree.settle_layout();
    const SemanticSnapshot snapshot = fixture.snapshot(5);
    const SemanticId container_id{container->id().slot(),
                                  container->id().generation(), 0};
    CHECK(snapshot.find(container_id) == nullptr);
    const SemanticId child_id{child->id().slot(), child->id().generation(), 0};
    const SemanticNode* node = snapshot.find(child_id);
    CHECK(node != nullptr);
    if (node != nullptr) {
        // The decorative container and the plain Stack (both node-less)
        // are transparent: the label has no semantic parent.
        CHECK(!node->parent.is_valid());
    }
}

void test_removal_invalidates_identity() {
    Fixture fixture;
    const SemanticSnapshot before = fixture.snapshot(1);
    const SemanticId note_id{fixture.note->id().slot(),
                             fixture.note->id().generation(), 0};
    (void)fixture.root->remove(fixture.note->id());
    fixture.tree.process_pending();
    // The removed view's identity is checked against the live tree: a
    // stale id no longer resolves.
    CHECK(fixture.tree.find(note_id.view()) == nullptr);
    const SemanticSnapshot after = fixture.snapshot(2);
    CHECK(after.find(note_id) == nullptr);
    const SemanticDelta delta = compute_semantic_delta(before, after);
    CHECK(delta.removed.size() == 1);
}

void test_action_contract() {
    Fixture fixture;
    const SemanticSnapshot snapshot = fixture.snapshot(1);
    const SemanticId action_id{fixture.action->id().slot(),
                               fixture.action->id().generation(), 0};
    const SemanticNode* node = snapshot.find(action_id);
    CHECK(node != nullptr);
    if (node != nullptr) {
        CHECK(node->actions.size() == 1);
        CHECK(node->actions[0] == SemanticActionId::Activate);
        // The node exposes the action's effect as its value.
        CHECK_NEAR(*node->value, 0.5, 1e-9);
    }
}

void test_transform_composition() {
    Fixture fixture;
    // An animated/translated child's semantic bounds follow the
    // presentation transform.
    fixture.action->set_transform(Transform::translation(30.0F, 0.0F));
    const SemanticSnapshot snapshot = fixture.snapshot(2);
    const SemanticNode* node =
        snapshot.find(SemanticId{fixture.action->id().slot(),
                                  fixture.action->id().generation(), 0});
    CHECK(node != nullptr);
    if (node != nullptr) {
        // The stack padding (10) plus the translation (30).
        CHECK_NEAR(node->bounds.origin.x, 40.0F, 0.5F);
    }
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    test_snapshot_structure();
    test_stable_identity_and_generation();
    test_content_change_delta();
    test_focus_states();
    test_hidden_and_disabled();
    test_decorative_exclusion();
    test_removal_invalidates_identity();
    test_action_contract();
    test_transform_composition();
    return ::fluido::test::summary("accessibility_semantics_tests");
}
