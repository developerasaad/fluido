// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 5 editing integration tests (IMPLEMENTATION.txt 11.3): the focused
// editing session over a real headless surface - the basic-keyboard
// fallback, the clipboard and IME host-service contracts with stale-result
// rejection, the IME state publication (content purpose, caret rect,
// surrounding text), the sensitive-data treatment and the runtime semantic
// tree/updates/actions (checked dispatch, no dangling ids, exactly-once
// actions, semantics-only publication without a render).

#include "test_harness.hpp"

#include <memory>
#include <string>
#include <utility>

#include "fontconfig_source.hpp"
#include "semantics_builder.hpp"
#include "tree.hpp"

#include <fluido/accessibility/semantics.hpp>
#include <fluido/runtime/headless.hpp>
#include <fluido/runtime/surface.hpp>
#include <fluido/text/text_buffer.hpp>
#include <fluido/ui/container.hpp>
#include <fluido/ui/label.hpp>
#include <fluido/ui/stack.hpp>

using namespace fluido;

namespace {

// The test editable target: a view that owns a TextBuffer, renders its
// display text, exposes the TextField semantics and routes typed text
// actions through the same editing model as the keyboard path.
class EditingField final : public View {
public:
    EditingField(std::string initial, std::string name)
        : name_(std::move(name)) {
        (void)buffer_.set_text(std::move(initial));
        AccessibilityProperties properties;
        properties.role = SemanticRole::TextField;
        properties.name = name_;
        set_accessibility(properties);
    }

    const TextBuffer& buffer() const noexcept { return buffer_; }
    TextBuffer& buffer() noexcept { return buffer_; }

    TextBuffer* editing_model() noexcept override { return &buffer_; }

    std::optional<Rect> editing_caret_rect() const noexcept override {
        if (!layout_.is_valid()) {
            return std::nullopt;
        }
        const TextCaret caret = layout_.caret(buffer_.caret());
        return Rect{Point{caret.x, 0.0F},
                    Size{1.0F, layout_.metrics().height}};
    }

    bool on_accessibility_action(const AccessibilityAction& action) override {
        // The typed text actions share the buffer model with keyboard
        // editing: one checked path.
        switch (action.action) {
        case SemanticActionId::SetText:
            if (!action.text.has_value()) {
                return false;
            }
            if (buffer_.set_text(*action.text).has_value()) {
                relayout_after_edit();
                return true;
            }
            return false;
        case SemanticActionId::InsertText:
            if (!action.text.has_value() || !action.text_start.has_value()) {
                return false;
            }
            if (buffer_
                    .insert_text(*action.text_start, *action.text)
                    .has_value()) {
                relayout_after_edit();
                return true;
            }
            return false;
        case SemanticActionId::DeleteText:
            if (!action.text_start.has_value() || !action.text_end.has_value()) {
                return false;
            }
            if (buffer_
                    .delete_range(*action.text_start, *action.text_end)
                    .has_value()) {
                relayout_after_edit();
                return true;
            }
            return false;
        case SemanticActionId::MoveCaret:
            if (!action.text_start.has_value()) {
                return false;
            }
            if (buffer_.set_caret(*action.text_start).has_value()) {
                invalidate_accessibility();
                return true;
            }
            return false;
        default:
            return false;
        }
    }

protected:
    Size measure(const Constraints& constraints,
                 const LayoutContext& context) override {
        return measure_text(constraints, context);
    }
    void paint(Painter&, const PaintContext&) const override {}

    void describe_accessibility(AccessibilityBuilder& builder) const
        override {
        if (accessibility().decorative) {
            return;
        }
        SemanticDraft draft;
        draft.role = accessibility().role.value_or(SemanticRole::TextField);
        draft.name =
            !accessibility().name.empty() ? accessibility().name : name_;
        draft.description = accessibility().description;
        draft.states.set(SemanticState::Editable);
        if (buffer_.is_sensitive()) {
            draft.states.set(SemanticState::Sensitive);
            draft.value_text = buffer_.masked_text();
        } else {
            draft.value_text = buffer_.text();
        }
        draft.actions.push_back(SemanticActionId::SetText);
        draft.actions.push_back(SemanticActionId::InsertText);
        draft.actions.push_back(SemanticActionId::DeleteText);
        draft.actions.push_back(SemanticActionId::MoveCaret);
        builder.add_node(std::move(draft));
    }

private:
    void relayout_after_edit() {
        invalidate_layout();
        invalidate_accessibility();
    }

    Size measure_text(const Constraints& constraints,
                      const LayoutContext& context);

    std::string name_;
    TextBuffer buffer_;
    TextLayout layout_;
};

Size EditingField::measure_text(const Constraints& constraints,
                                 const LayoutContext& context) {
    TextSystem* text_system = context.text_system();
    if (text_system == nullptr) {
        return Size{constraints.minimum.width, 24.0F};
    }
    const TextStyle style = context.appearance().text_style(TextRole::Body);
    const TextConstraints text_constraints{
        constraints.maximum.width > 0.0F ? constraints.maximum.width : 0.0F,
        0};
    const std::string display = buffer_.display_text();
    Result<TextLayout> laid =
        text_system->layout(display, style, text_constraints);
    if (!laid.has_value()) {
        layout_ = TextLayout{};
        return Size{constraints.minimum.width, 24.0F};
    }
    layout_ = *laid;
    return Size{
        std::clamp(layout_.metrics().width, constraints.minimum.width,
                   constraints.maximum.width),
        std::clamp(layout_.metrics().height, constraints.minimum.height,
                   constraints.maximum.height)};
}

InputEvent key_down(std::uint32_t logical_key,
                    InputModifiers modifiers = {}) {
    InputEvent event;
    event.kind = InputEvent::Kind::KeyDown;
    event.physical_key = PhysicalKey::Unknown;
    event.logical_key = logical_key;
    event.modifiers = modifiers;
    return event;
}

InputEvent key_down_physical(PhysicalKey physical,
                              InputModifiers modifiers = {}) {
    InputEvent event;
    event.kind = InputEvent::Kind::KeyDown;
    event.physical_key = physical;
    event.logical_key = 0;
    event.modifiers = modifiers;
    return event;
}

struct Harness {
    std::unique_ptr<HeadlessHost> host;
    SurfaceId surface{};
    Surface* surface_object = nullptr;
    Stack* root = nullptr;
    EditingField* field = nullptr;
    Label* caption = nullptr;

    Harness() {
        auto created = HeadlessHost::create();
        CHECK(created.has_value());
        if (!created.has_value()) {
            return;
        }
        host = std::move(created.value());
        const Result<SurfaceId> made = host->create_surface(SurfaceOptions{
            SurfaceMetrics{Size{300.0F, 200.0F}, PixelSize{300, 200},
                           Scale{1.0F}, 1},
            AppearancePreferences{}, SurfaceAlpha::Opaque});
        CHECK(made.has_value());
        surface = made.value_or(SurfaceId{});
        surface_object = host->find_surface(surface);
        auto owned = std::make_unique<Stack>(Axis::Vertical);
        root = owned.get();
        root->set_padding(Insets{10.0F, 10.0F, 10.0F, 10.0F});
        field = &root->emplace<EditingField>("hello", "Entry");
        caption = &root->emplace<Label>("Caption");
        (void)surface_object->set_root(std::move(owned));
        // Tab walks focus over the eligible views: the root stack first,
        // then the field - which binds the editing session. The caret
        // starts at the field's end (a click-like placement).
        host->dispatch(surface, key_down_physical(PhysicalKey::Tab));
        host->dispatch(surface, key_down_physical(PhysicalKey::Tab));
        (void)field->buffer().set_caret(field->buffer().length());
    }
};

} // namespace

void test_keyboard_typing_and_backspace() {
    Harness harness;
    if (harness.field == nullptr) {
        return;
    }
    // The focused field's buffer receives the typing.
    CHECK_EQ(harness.field->buffer().text(), std::string("hello"));
    for (const char c : std::string(" wo")) {
        harness.host->dispatch(harness.surface, key_down(c));
    }
    CHECK_EQ(harness.field->buffer().text(), std::string("hello wo"));
    harness.host->dispatch(harness.surface,
                           key_down_physical(PhysicalKey::Backspace));
    CHECK_EQ(harness.field->buffer().text(), std::string("hello w"));
    // Arrow navigation and selection.
    harness.host->dispatch(harness.surface,
                           key_down_physical(PhysicalKey::Left));
    CHECK_EQ(harness.field->buffer().caret(), 6u);
    harness.host->dispatch(
        harness.surface,
        key_down_physical(PhysicalKey::Right,
                          InputModifiers{true, false, false, false}));
    CHECK_EQ(harness.field->buffer().selection_start(), 6u);
    CHECK_EQ(harness.field->buffer().selection_end(), 7u);
    // Select-all replaces the content with typing.
    harness.host->dispatch(
        harness.surface,
        key_down('a', InputModifiers{false, true, false, false}));
    CHECK_EQ(harness.field->buffer().selection_start(), 0u);
    harness.host->dispatch(harness.surface, key_down('X'));
    CHECK_EQ(harness.field->buffer().text(), std::string("X"));
}

void test_clipboard_contracts() {
    Harness harness;
    if (harness.field == nullptr) {
        return;
    }
    // Copy the selection into the host's clipboard.
    (void)harness.field->buffer().set_selection(0u, 5u);
    harness.host->dispatch(
        harness.surface,
        key_down('c', InputModifiers{false, true, false, false}));
    CHECK_EQ(harness.host->clipboard_text(), std::string("hello"));
    CHECK_EQ(harness.field->buffer().text(), std::string("hello")); // copy

    // Cut removes the selection.
    (void)harness.field->buffer().set_selection(0u, 5u);
    harness.host->dispatch(
        harness.surface,
        key_down('x', InputModifiers{false, true, false, false}));
    CHECK_EQ(harness.field->buffer().text(), std::string(""));
    CHECK_EQ(harness.host->clipboard_text(), std::string("hello"));

    // Paste: the asynchronous completion arrives at the host boundary
    // (step_frame), inserting into the focused buffer.
    harness.host->dispatch(
        harness.surface,
        key_down('v', InputModifiers{false, true, false, false}));
    // Before the boundary the transfer is still pending.
    CHECK_EQ(harness.field->buffer().text(), std::string(""));
    (void)harness.host->step_frame(harness.surface);
    CHECK_EQ(harness.field->buffer().text(), std::string("hello"));
}

void test_ime_contracts() {
    Harness harness;
    if (harness.field == nullptr) {
        return;
    }
    // Move the caret to the end; a focus event triggers the IME state
    // republication of the current observable state.
    (void)harness.field->buffer().set_caret(5u);
    InputEvent focus_gained;
    focus_gained.kind = InputEvent::Kind::FocusGained;
    harness.host->dispatch(harness.surface, focus_gained);

    // The IME state publication of the focused editable target.
    CHECK(harness.host->ime_state_published(harness.surface));
    CHECK(harness.host->last_ime_enabled(harness.surface));
    CHECK(harness.host->last_ime_purpose(harness.surface) ==
          TextBuffer::Purpose::Normal);
    const auto caret_rect = harness.host->last_ime_caret_rect(harness.surface);
    CHECK(caret_rect.has_value());
    if (caret_rect.has_value()) {
        CHECK(caret_rect->origin.x >= 10.0F); // the stack padding
        CHECK(caret_rect->size.height > 0.0F);
    }
    const auto surrounding =
        harness.host->last_ime_surrounding(harness.surface);
    CHECK(surrounding.has_value());
    if (surrounding.has_value()) {
        CHECK_EQ(surrounding->window, std::string("hello"));
        CHECK_EQ(surrounding->cursor, 5u);
    }

    // Preedit then commit through the host's IME delivery.
    TextBuffer::ImeUpdate preedit;
    preedit.preedit_text = "XY";
    preedit.preedit_cursor_begin = 2u;
    preedit.preedit_cursor_end = 2u;
    CHECK(harness.host->ime_update(harness.surface, preedit).has_value());
    CHECK(harness.field->buffer().has_composition());
    CHECK_EQ(harness.field->buffer().display_text(),
             std::string("helloXY"));
    TextBuffer::ImeUpdate commit;
    commit.commit_text = " world";
    CHECK(harness.host->ime_update(harness.surface, commit).has_value());
    CHECK(!harness.field->buffer().has_composition());
    CHECK_EQ(harness.field->buffer().text(), std::string("hello world"));

    // An IME update for a surface without a focused editable target is
    // rejected: no fake delivery.
    const SurfaceId unknown{9999, 1};
    CHECK(!harness.host->ime_update(unknown, preedit).has_value());
}

void test_sensitive_treatment() {
    Harness harness;
    if (harness.field == nullptr) {
        return;
    }
    harness.field->buffer().set_sensitive(true);
    // A focus event republishes the IME state: the sensitive field
    // exposes no surrounding text.
    InputEvent focus_gained;
    focus_gained.kind = InputEvent::Kind::FocusGained;
    harness.host->dispatch(harness.surface, focus_gained);
    CHECK(!harness.host->last_ime_surrounding(harness.surface).has_value());

    // Copy of sensitive content never writes the clipboard.
    harness.host->set_clipboard_text("clean");
    (void)harness.field->buffer().set_selection(0u, 5u);
    harness.host->dispatch(
        harness.surface,
        key_down('c', InputModifiers{false, true, false, false}));
    CHECK_EQ(harness.host->clipboard_text(), std::string("clean"));
    // The semantic value is masked, the state Sensitive.
    (void)harness.host->step_frame(harness.surface);
    const SemanticSnapshot& snapshot = harness.surface_object
                                            ->semantic_snapshot();
    const SemanticNode* node = snapshot.find(SemanticId{
        harness.field->id().slot(), harness.field->id().generation(), 0});
    CHECK(node != nullptr);
    if (node != nullptr) {
        CHECK(node->states.has(SemanticState::Sensitive));
        CHECK(node->value_text.find("hello") == std::string::npos);
    }
}

void test_semantic_tree_and_actions() {
    std::printf("st: enter\n");
    Harness harness;
    if (harness.field == nullptr) {
        return;
    }
    std::printf("st: harness up\n");
    (void)harness.host->step_frame(harness.surface, /*force=*/true);
    std::printf("st: rendered\n");
    const SemanticSnapshot& snapshot =
        harness.surface_object->semantic_snapshot();
    CHECK(snapshot.node_count() >= 2);
    const SemanticNode* field = snapshot.find(SemanticId{
        harness.field->id().slot(), harness.field->id().generation(), 0});
    const SemanticNode* caption = snapshot.find(SemanticId{
        harness.caption->id().slot(), harness.caption->id().generation(), 0});
    CHECK(field != nullptr);
    CHECK(caption != nullptr);
    if (field != nullptr) {
        CHECK_EQ(field->name, std::string("Entry"));
        CHECK(field->role == SemanticRole::TextField);
        CHECK(field->states.has(SemanticState::Editable));
        CHECK(field->states.has(SemanticState::Focused));
        CHECK(field->actions.size() == 4);
        CHECK_EQ(field->value_text, std::string("hello"));
    }
    if (caption != nullptr) {
        CHECK_EQ(caption->name, std::string("Caption"));
        CHECK(caption->role == SemanticRole::Text);
        CHECK(!caption->states.has(SemanticState::Focused));
    }

    // The focused keyboard action path: SetText through the checked
    // dispatch performs exactly once.
    const SemanticId target{harness.field->id().slot(),
                            harness.field->id().generation(), 0};
    std::printf("st: checked\n");
    AccessibilityAction action;
    action.target = target;
    action.action = SemanticActionId::SetText;
    action.text = "replaced";
    CHECK(harness.surface_object->dispatch_accessibility(action).has_value());
    std::printf("st: settext dispatched\n");
    CHECK_EQ(harness.field->buffer().text(), std::string("replaced"));

    // Unsupported actions are refused; unknown targets are rejected.
    AccessibilityAction unsupported = action;
    unsupported.action = SemanticActionId::Activate;
    CHECK(!harness.surface_object->dispatch_accessibility(unsupported)
               .has_value());
    AccessibilityAction stale = action;
    stale.target = SemanticId{9999, 9, 0};
    CHECK(!harness.surface_object->dispatch_accessibility(stale)
               .has_value());
    std::printf("st: rejections checked\n");
    // Removing the view invalidates the action target.
    (void)harness.root->remove(harness.field->id());
    std::printf("st: removed\n");
    (void)harness.host->step_frame(harness.surface, /*force=*/true);
    std::printf("st: stepped after removal\n");
    CHECK(!harness.surface_object->dispatch_accessibility(action)
               .has_value());
    std::printf("st: stale dispatch rejected\n");
}

void test_semantics_only_publication() {
    Harness harness;
    if (harness.field == nullptr) {
        return;
    }
    // Settle the surface: everything rendered, idle afterwards.
    (void)harness.host->settle(Duration::from_seconds(5.0));
    const std::uint32_t publications_before =
        harness.host->semantic_publication_count(harness.surface);
    const std::uint64_t rendered_before =
        harness.surface_object->rendered_scene_generation();
    const std::uint64_t semantics_before =
        harness.surface_object->semantic_snapshot().generation();

    // A semantics-only change (an accessible name change): published with
    // no visual frame.
    AccessibilityProperties properties;
    properties.role = SemanticRole::Text;
    properties.name = "Renamed caption";
    harness.caption->set_accessibility(properties);
    const Result<bool> stepped = harness.host->step_frame(harness.surface);
    CHECK(stepped.has_value());
    CHECK(!stepped.value_or(true)); // no frame rendered
    CHECK(harness.host->semantic_publication_count(harness.surface) >
          publications_before);
    CHECK(harness.surface_object->semantic_snapshot().generation() >
          semantics_before);
    CHECK_EQ(harness.surface_object->rendered_scene_generation(),
             rendered_before); // no unnecessary render
    const SemanticNode* renamed = harness.surface_object->semantic_snapshot()
                                      .find(SemanticId{
                                          harness.caption->id().slot(),
                                          harness.caption->id().generation(),
                                          0});
    CHECK(renamed != nullptr);
    if (renamed != nullptr) {
        CHECK_EQ(renamed->name, std::string("Renamed caption"));
        CHECK(renamed->role == SemanticRole::Text);
    }
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("editing: begin keyboard\n");
    test_keyboard_typing_and_backspace();
    std::printf("editing: keyboard done\n");
    test_clipboard_contracts();
    std::printf("editing: clipboard done\n");
    test_ime_contracts();
    std::printf("editing: ime done\n");
    test_sensitive_treatment();
    std::printf("editing: sensitive done\n");
    test_semantic_tree_and_actions();
    std::printf("editing: semantic tree done\n");
    test_semantics_only_publication();
    std::printf("editing: semantics-only done\n");
    const int result = ::fluido::test::summary("editing_integration_tests");
    std::printf("editing: summary %d\n", result);
    // Fontconfig is process-global state; the exit seam releases it
    // (the established pattern of every text-using test executable).
    text::finalize_process_fonts();
    std::printf("editing: fonts finalized\n");
    return result;
}
