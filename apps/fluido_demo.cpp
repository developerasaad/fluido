// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// fluido-demo: the Phase 6 native demonstration application
// (IMPLEMENTATION.txt section 12, the owner's testing-package mandate).
// A small coherent consumer of the public application/runtime/view APIs:
// multiple native windows (the second one translucent), glass materials
// over an original backdrop, typography and the editing model, a native
// popup with appearance switching, spring animation retargeting, and the
// compositor's own focus, resize and scale behavior. It demonstrates
// exactly what the current framework implements - no simulated UI, no
// second renderer, no Phase 7 controls.
//
// Usage: fluido-demo [--quit-after-ms N]
//   --quit-after-ms N   quit by itself after N milliseconds (the bounded
//                       smoke run of the validation suites; interactive
//                       use omits it and closes the window).

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <fluido/accessibility/semantics.hpp>
#include <fluido/animation/animation.hpp>
#include <fluido/appearance/appearance.hpp>
#include <fluido/application/application.hpp>
#include <fluido/application/popup.hpp>
#include <fluido/application/window.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/transform.hpp>
#include <fluido/graphics/painter.hpp>
#include <fluido/graphics/shape.hpp>
#include <fluido/input/event.hpp>
#include <fluido/runtime/runtime.hpp>
#include <fluido/runtime/surface.hpp>
#include <fluido/text/text_buffer.hpp>
#include <fluido/text/text_system.hpp>
#include <fluido/ui/divider.hpp>
#include <fluido/ui/event_context.hpp>
#include <fluido/ui/label.hpp>
#include <fluido/ui/layout.hpp>
#include <fluido/ui/overlay.hpp>
#include <fluido/ui/panel.hpp>
#include <fluido/ui/stack.hpp>
#include <fluido/ui/view.hpp>

using namespace fluido;

namespace {

// ---------------------------------------------------------------------------
// The backdrop of the main window: an original stepped gradient with a
// checker band. The glass and frost materials below sample this actual
// content, so blur, refraction and tint are visible against real pixels.
// ---------------------------------------------------------------------------
class GradientBackdrop final : public View {
protected:
    Size measure(const Constraints& constraints,
                 const LayoutContext&) override {
        return constraints.maximum;
    }

    void paint(Painter& painter, const PaintContext& context) const
        override {
        const Rect frame{Point{}, context.bounds().size};
        const float width = frame.size.width;
        const float height = frame.size.height;
        const ColorRoles& colors = context.appearance().colors();
        painter.fill_rect(frame, colors.canvas);
        // The stepped indigo gradient: six bands of one original ramp.
        for (int band = 0; band < 6; ++band) {
            const float weight = float(band) / 5.0F;
            const auto tone = std::uint8_t(196.0F - weight * 128.0F);
            painter.fill_rect(
                Rect{Point{0.0F, float(band) * height / 6.0F},
                     Size{width, height / 6.0F + 1.0F}},
                Color::from_srgb8(std::uint8_t(tone * 0.6F), tone,
                                  std::uint8_t(255 - weight * 24.0F), 255));
        }
        // The checker band: 14-pixel squares of two original tones.
        const float square = 14.0F;
        const float band_top = height - square * 6.0F;
        for (int y = 0; y < 6; ++y) {
            for (int x = 0; float(x) * square < width && x < 64; ++x) {
                const bool odd = (x + y) % 2 == 0;
                painter.fill_rect(
                    Rect{Point{float(x) * square,
                               band_top + float(y) * square},
                         Size{square, square}},
                    Color::from_srgb8(odd ? 96 : 176, odd ? 176 : 96, 150,
                                      255));
            }
        }
    }
};

// ---------------------------------------------------------------------------
// The material demonstration view: a frost panel, a functional glass panel
// and an interactive glass panel over the window's own backdrop, with a
// clipped foreground label proving material/content ordering.
// ---------------------------------------------------------------------------
class MaterialShowcase final : public View {
public:
    explicit MaterialShowcase(std::string caption)
        : caption_(std::move(caption)) {
        AccessibilityProperties properties;
        properties.role = SemanticRole::Text;
        properties.name = caption_;
        set_accessibility(properties);
    }

protected:
    Size measure(const Constraints& constraints,
                 const LayoutContext&) override {
        return Size{constraints.maximum.width,
                    std::clamp(96.0F, constraints.minimum.height,
                               constraints.maximum.height)};
    }

    void paint(Painter& painter, const PaintContext& context) const
        override {
        const AppearanceSnapshot& appearance = context.appearance();
        const Rect frame{Point{}, context.bounds().size};
        constexpr float radius = 16.0F;
        const float third = frame.size.width / 3.0F;
        const Rect frost{Point{8.0F, 8.0F},
                         Size{third - 12.0F, frame.size.height - 16.0F}};
        const Rect glass{Point{third + 4.0F, 8.0F},
                         Size{third - 8.0F, frame.size.height - 16.0F}};
        const Rect interactive{
            Point{2.0F * third, 8.0F},
            Size{third - 8.0F, frame.size.height - 16.0F}};
        painter.draw_material(Shape::rounded_rect(frost, radius),
                              appearance.frost_panel());
        painter.draw_material(Shape::rounded_rect(glass, radius),
                              appearance.glass_functional());
        painter.draw_material(Shape::rounded_rect(interactive, radius),
                              appearance.glass_interactive());
        // A clipped foreground label over the glass panel.
        {
            auto scoped = painter.clip(glass);
            const Rect inset =
                glass.inset(Insets{14.0F, 10.0F, 14.0F, 10.0F});
            TextSystem* text = context.text_system();
            if (text != nullptr) {
                const TextStyle style =
                    appearance.text_style(TextRole::Caption);
                const TextConstraints limits{inset.size.width, 1};
                const Result<TextLayout> laid =
                    text->layout(caption_, style, limits);
                if (laid.has_value()) {
                    painter.draw_text(*laid,
                                      Point{inset.origin.x,
                                            glass.origin.y + 12.0F},
                                      appearance.colors().text_primary);
                }
            }
        }
    }

private:
    std::string caption_;
};

// ---------------------------------------------------------------------------
// The editing field: the Phase 5 editing model rendered through the
// public paint contract (the same pattern the editing fixtures use; the
// TextField control itself is Phase 7). Keyboard text, IME composition,
// clipboard and drops route into this buffer through the host services.
// ---------------------------------------------------------------------------
class DemoField final : public View {
public:
    explicit DemoField(std::string name) : name_(std::move(name)) {
        AccessibilityProperties properties;
        properties.role = SemanticRole::TextField;
        properties.name = name_;
        set_accessibility(properties);
    }

    TextBuffer& buffer() noexcept { return buffer_; }

    TextBuffer* editing_model() noexcept override { return &buffer_; }

    std::optional<Rect> editing_caret_rect() const noexcept override {
        if (!layout_.is_valid()) {
            return std::nullopt;
        }
        const TextCaret caret = layout_.caret(buffer_.caret());
        return Rect{Point{caret.x, 0.0F},
                    Size{1.2F, layout_.metrics().height}};
    }

protected:
    Size measure(const Constraints& constraints,
                 const LayoutContext& context) override {
        TextSystem* text = context.text_system();
        if (text == nullptr) {
            return Size{constraints.minimum.width, 30.0F};
        }
        const TextStyle style =
            context.appearance().text_style(TextRole::Body);
        const TextConstraints limits{constraints.maximum.width, 0};
        const Result<TextLayout> laid =
            text->layout(buffer_.display_text(), style, limits);
        if (!laid.has_value()) {
            return Size{constraints.minimum.width, 30.0F};
        }
        layout_ = *laid;
        return Size{constraints.maximum.width,
                    std::max(layout_.metrics().height + 12.0F,
                             constraints.minimum.height)};
    }

    void paint(Painter& painter, const PaintContext& context) const
        override {
        if (!layout_.is_valid()) {
            return;
        }
        const ColorRoles& colors = context.appearance().colors();
        const Rect frame{Point{}, context.bounds().size};
        painter.fill_rounded_rect(frame, 7.0F, colors.field);
        const Rect inset = frame.inset(Insets{8.0F, 4.0F, 8.0F, 4.0F});
        if (const std::uint32_t start = buffer_.selection_start(),
            end = buffer_.selection_end();
            start != end) {
            const TextCaret from = layout_.caret(start);
            const TextCaret to = layout_.caret(end);
            painter.fill_rect(
                Rect{Point{inset.origin.x + std::min(from.x, to.x),
                           inset.origin.y},
                     Size{std::abs(to.x - from.x),
                          layout_.metrics().height}},
                colors.selection);
        }
        painter.draw_text(layout_, inset.origin, colors.text_primary);
        const TextCaret caret = layout_.caret(buffer_.caret());
        painter.fill_rect(
            Rect{Point{inset.origin.x + caret.x, inset.origin.y + 1.0F},
                 Size{1.2F, layout_.metrics().height}},
            colors.text_primary);
        if (buffer_.has_composition()) {
            const TextBuffer::Composition& composition =
                buffer_.composition();
            const TextCaret from =
                layout_.caret(composition.replacement_start);
            const TextCaret to =
                layout_.caret(composition.replacement_end);
            painter.fill_rect(
                Rect{Point{inset.origin.x + from.x,
                           inset.origin.y +
                               layout_.metrics().height - 1.0F},
                     Size{std::max(to.x - from.x, 2.0F), 1.0F}},
                colors.accent);
        }
    }

    EventResult on_event(const InputEvent& event, EventContext& context)
        override {
        if (event.kind == InputEvent::Kind::PointerPress) {
            context.request_focus();
        }
        return EventResult::Unhandled;
    }

private:
    std::string name_;
    TextBuffer buffer_;
    mutable TextLayout layout_;
};

// ---------------------------------------------------------------------------
// A menu item of the native popup: a press runs its command. The popup's
// focus scope, dismissal and focus restoration belong to the host role.
// ---------------------------------------------------------------------------
class MenuItemView final : public View {
public:
    MenuItemView(std::string label, std::function<void()> action)
        : label_(std::move(label)), action_(std::move(action)) {
        AccessibilityProperties properties;
        properties.role = SemanticRole::MenuItem;
        properties.name = label_;
        set_accessibility(properties);
    }

protected:
    Size measure(const Constraints& constraints,
                 const LayoutContext& context) override {
        const float line =
            context.appearance().text_style(TextRole::Control)
                .metrics()
                .line_height;
        return Size{constraints.minimum.width, std::max(line, 26.0F)};
    }

    void paint(Painter& painter, const PaintContext& context) const
        override {
        const Rect frame{Point{}, context.bounds().size};
        const ColorRoles& colors = context.appearance().colors();
        if (pressed_) {
            painter.fill_rounded_rect(frame, 6.0F, colors.control_pressed);
        } else if (hovered_) {
            painter.fill_rounded_rect(frame, 6.0F, colors.control_hover);
        }
        TextSystem* text = context.text_system();
        if (text != nullptr) {
            const TextStyle style =
                context.appearance().text_style(TextRole::Control);
            const TextConstraints limits{
                std::max(frame.size.width - 16.0F, 1.0F), 1};
            const Result<TextLayout> laid =
                text->layout(label_, style, limits);
            if (laid.has_value()) {
                painter.draw_text(*laid, Point{8.0F, 4.0F},
                                  colors.text_primary);
            }
        }
    }

    EventResult on_event(const InputEvent& event, EventContext& context)
        override {
        switch (event.kind) {
        case InputEvent::Kind::PointerEnter:
            hovered_ = true;
            invalidate_paint();
            return EventResult::Handled;
        case InputEvent::Kind::PointerLeave:
            hovered_ = false;
            pressed_ = false;
            invalidate_paint();
            return EventResult::Handled;
        case InputEvent::Kind::PointerPress:
            pressed_ = true;
            context.request_focus();
            invalidate_paint();
            return EventResult::Handled;
        case InputEvent::Kind::PointerRelease:
            if (pressed_) {
                pressed_ = false;
                invalidate_paint();
                if (action_) {
                    action_();
                }
            }
            return EventResult::Handled;
        default:
            return EventResult::Unhandled;
        }
    }

private:
    std::string label_;
    std::function<void()> action_;
    bool hovered_ = false;
    bool pressed_ = false;
};

// ---------------------------------------------------------------------------
// The shared state of the demonstration. The view borrows (the spring
// panel) are dispatch-time references into the main window's live tree;
// they resolve through the window handle again before every use.
// ---------------------------------------------------------------------------
struct DemoState {
    Application* app = nullptr;
    Window* main_window = nullptr;
    PopupId popup{};
    bool popup_open = false;
    bool spring_toward_left = true;
    // The spring panel's checked identity, resolved after the tree's
    // attachment; actions re-resolve the live view through it.
    ViewId spring_panel_id{};
};

AppearancePreferences appearance_with(bool dark) {
    AppearancePreferences preferences;
    preferences.color_appearance = dark ? ColorAppearance::Dark
                                         : ColorAppearance::Light;
    return preferences;
}

void nudge_spring(DemoState& state) {
    if (state.main_window == nullptr) {
        return;
    }
    Surface* surface = state.main_window->surface();
    if (surface == nullptr) {
        return;
    }
    // The owner-thread borrow of the live spring panel; the transaction's
    // model mutation runs synchronously inside animate() on this thread,
    // so the borrow stays within one dispatch boundary.
    View* target = surface->find_view(state.spring_panel_id);
    if (target == nullptr) {
        return;
    }
    const bool to_left = !state.spring_toward_left;
    state.spring_toward_left = to_left;
    const Result<AnimationSpec> spec = AnimationSpec::spring(0.32, 0.78);
    if (!spec.has_value()) {
        return;
    }
    // The model target changes inside the transaction; the presentation
    // animates from the current value with carried velocity.
    const float offset_x = to_left ? 0.0F : 340.0F;
    (void)surface->animate(*spec, [target, offset_x]() {
        target->set_transform(Transform::translation(offset_x, 0.0F));
    });
}

// Builds and shows the native popup menu.
void open_menu(DemoState& state, const Rect& anchor) {
    if (state.popup_open || state.app == nullptr ||
        state.main_window == nullptr) {
        return;
    }
    PopupOptions options;
    options.parent.window = state.main_window->id();
    options.anchor.rectangle = anchor;
    options.anchor.requested_width = 224;
    options.anchor.requested_height = 150;
    options.grab = true;
    auto popup = state.app->create_popup(options);
    if (!popup.has_value()) {
        return;
    }
    state.popup = *popup;
    state.popup_open = true;
    Popup* live = state.app->find_popup(*popup);
    if (live == nullptr || live->surface() == nullptr) {
        return;
    }
    auto close = [&state]() {
        if (!state.popup_open) {
            return;
        }
        Popup* live_popup = state.app->find_popup(state.popup);
        if (live_popup != nullptr) {
            (void)live_popup->dismiss();
        }
    };
    auto menu = std::make_unique<Stack>(Axis::Vertical);
    menu->set_padding(Insets{6.0F, 6.0F, 6.0F, 6.0F});
    menu->set_spacing(2.0F);
    menu->add(std::make_unique<MenuItemView>(
        "Dark appearance", [&state, close]() {
            if (state.main_window != nullptr) {
                (void)state.main_window->surface()->set_appearance(
                    appearance_with(true));
            }
            close();
        }));
    menu->add(std::make_unique<MenuItemView>(
        "Light appearance", [&state, close]() {
            if (state.main_window != nullptr) {
                (void)state.main_window->surface()->set_appearance(
                    appearance_with(false));
            }
            close();
        }));
    menu->add(std::make_unique<MenuItemView>(
        "Nudge the spring", [&state, close]() {
            nudge_spring(state);
            close();
        }));
    menu->add(std::make_unique<MenuItemView>("Close menu", close));
    (void)live->surface()->set_root(std::move(menu));
}

} // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::optional<long long> quit_after_ms;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--quit-after-ms") == 0 && i + 1 < argc) {
            quit_after_ms = std::atoll(argv[++i]);
        } else {
            std::fprintf(stderr, "usage: fluido-demo [--quit-after-ms N]\n");
            return 2;
        }
    }

    ApplicationOptions options;
    options.quit_on_last_window_close = true;
    auto created = Application::create(options);
    if (!created.has_value()) {
        std::printf("fluido-demo: application creation failed: %s\n",
                    created.error().message().c_str());
        return 1;
    }
    std::unique_ptr<Application> app = std::move(created.value());
    Runtime& runtime = app->runtime();

    DemoState state;
    state.app = app.get();

    // --- The main window. -----------------------------------------------
    WindowOptions main_options;
    main_options.title = "Fluido - Phase 6 demonstration";
    main_options.app_id = "fluido.demo";
    main_options.size = Size{720.0F, 540.0F};
    main_options.min_size = Size{480.0F, 360.0F};
    auto main_id = app->create_window(main_options);
    if (!main_id.has_value()) {
        std::printf("fluido-demo: window creation failed: %s\n",
                    main_id.error().message().c_str());
        return 1;
    }
    Window* window = app->find_window(*main_id);
    if (window == nullptr || window->surface() == nullptr) {
        std::printf("fluido-demo: the main window is missing\n");
        return 1;
    }
    state.main_window = window;
    Surface* surface = window->surface();

    // --- The translucent second window. ------------------------------------
    WindowOptions side_options;
    side_options.title = "Fluido - translucency";
    side_options.app_id = "fluido.demo";
    side_options.size = Size{320.0F, 220.0F};
    side_options.alpha = WindowAlpha::Translucent;
    auto side_id = app->create_window(side_options);
    if (side_id.has_value()) {
        Window* side = app->find_window(*side_id);
        if (side != nullptr && side->surface() != nullptr) {
            auto veil = std::make_unique<Panel>();
            veil->set_surface_role(SurfaceRole::FloatingPanel);
            veil->set_opacity(0.55F);
            auto veil_stack = std::make_unique<Stack>(Axis::Vertical);
            veil_stack->set_padding(Insets{14.0F, 12.0F, 14.0F, 12.0F});
            auto& veil_title =
                veil_stack->emplace<Label>("Translucent window");
            veil_title.set_text_role(TextRole::SectionHeading);
            auto& veil_note = veil_stack->emplace<Label>(
                "This surface presents premultiplied alpha");
            veil_note.set_text_role(TextRole::Caption);
            veil->add(std::move(veil_stack));
            (void)side->surface()->set_root(std::move(veil));
        }
    }

    // --- The main window's content. ---------------------------------------
    auto root = std::make_unique<Overlay>();
    root->add(std::make_unique<GradientBackdrop>());

    auto column = std::make_unique<Stack>(Axis::Vertical);
    column->set_padding(Insets{18.0F, 14.0F, 18.0F, 14.0F});
    column->set_spacing(10.0F);

    auto& title = column->emplace<Label>("Fluido");
    title.set_text_role(TextRole::Heading);
    auto& subtitle = column->emplace<Label>(
        "Phase 6 native demonstration - materials, editing, popups and "
        "motion");
    subtitle.set_text_role(TextRole::Secondary);
    column->emplace<Divider>(Axis::Horizontal);

    auto field = std::make_unique<DemoField>("demo field");
    DemoField* field_view = field.get();
    (void)field_view->buffer().set_text("Type here");
    LayoutProperties field_layout;
    field_layout.preferred_height = 32.0F;
    field->set_layout(field_layout);
    column->add(std::move(field));

    auto& hint = column->emplace<Label>(
        "The field receives keyboard text, IME, clipboard and drops");
    hint.set_text_role(TextRole::Caption);

    auto showcase = std::make_unique<MaterialShowcase>(
        "Frost and glass over the backdrop");
    column->add(std::move(showcase));

    // The spring row: the floating panel target and its nudge hotspot.
    auto spring_row = std::make_unique<Overlay>();
    auto spring_panel = std::make_unique<Panel>();
    spring_panel->set_surface_role(SurfaceRole::FloatingPanel);
    auto spring_stack = std::make_unique<Stack>(Axis::Vertical);
    spring_stack->set_padding(Insets{10.0F, 8.0F, 10.0F, 8.0F});
    auto& spring_label = spring_stack->emplace<Label>("Spring target");
    spring_label.set_text_role(TextRole::Control);
    spring_panel->add(std::move(spring_stack));
    LayoutProperties spring_layout;
    spring_layout.preferred_width = 150.0F;
    spring_layout.cross_alignment = CrossAxisAlignment::Start;
    spring_panel->set_layout(spring_layout);
    // The stable borrow of the panel object (the tree keeps its address);
    // captured before the owning pointer moves into the tree.
    Panel* spring_panel_view = spring_panel.get();
    spring_row->add(std::move(spring_panel));

    auto nudge = std::make_unique<MenuItemView>(
        "Open the menu and nudge the spring",
        [&state, spring_panel_view]() {
            nudge_spring(state);
            if (spring_panel_view != nullptr) {
                open_menu(state, spring_panel_view->bounds());
            }
        });
    LayoutProperties nudge_layout;
    nudge_layout.preferred_height = 30.0F;
    nudge_layout.cross_alignment = CrossAxisAlignment::End;
    nudge->set_layout(nudge_layout);
    spring_row->add(std::move(nudge));
    auto& nudge_hint = spring_row->emplace<Label>(
        "Press: the panel springs, the native popup opens");
    nudge_hint.set_text_role(TextRole::Caption);
    LayoutProperties hint_layout;
    hint_layout.cross_alignment = CrossAxisAlignment::End;
    nudge_hint.set_layout(hint_layout);
    column->add(std::move(spring_row));

    root->add(std::move(column));
    (void)surface->set_root(std::move(root));

    // The tree is attached: the spring panel's checked identity is
    // available for the actions now.
    state.spring_panel_id = spring_panel_view->id();

    // --- The bounded self-exit of the validation smoke run. ---------------
    // The watcher lives at main's function scope: the queued copies hold a
    // reference to this object and re-post it from the runtime's posted-
    // work loop, so the object must outlive app->run() (a block-scoped
    // declaration ends its lifetime before run() starts and the copies
    // would read a destroyed stack object).
    std::function<void(Runtime&)> watcher;
    if (quit_after_ms.has_value()) {
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::milliseconds(*quit_after_ms);
        watcher = [&runtime, &app, &watcher,
                   deadline](Runtime&) {
            if (std::chrono::steady_clock::now() >= deadline) {
                app->quit(0);
                return;
            }
            (void)runtime.post(watcher);
        };
        (void)runtime.post(watcher);
    }

    const Result<int> outcome = app->run();
    if (!outcome.has_value()) {
        std::printf("fluido-demo: run failed: %s\n",
                    outcome.error().message().c_str());
        return 1;
    }
    return outcome.value();
}
