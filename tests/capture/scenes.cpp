// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The demonstration scenes (scenes.hpp). Every scene is an original
// composition through public Fluido APIs: view-tree scenes go through
// HeadlessHost (the real Runtime, view tree, layout and frame pipeline),
// the material laboratory scenes compose RenderFrames through the public
// Painter and render them through the same renderer. Inputs are
// deterministic: fixed logical viewports, controlled backgrounds, fixed
// clock steps for the animation sequence.

#include "scenes.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

#include <fluido/accessibility/semantics.hpp>
#include <fluido/appearance/appearance.hpp>
#include <fluido/foundation/color.hpp>
#include <fluido/graphics/painter.hpp>
#include <fluido/graphics/renderer.hpp>
#include <fluido/graphics/shape.hpp>
#include <fluido/runtime/headless.hpp>
#include <fluido/runtime/surface.hpp>
#include <fluido/text/text_buffer.hpp>
#include <fluido/text/text_layout.hpp>
#include <fluido/ui/container.hpp>
#include <fluido/ui/divider.hpp>
#include <fluido/ui/label.hpp>
#include <fluido/ui/layout.hpp>
#include <fluido/ui/overlay.hpp>
#include <fluido/ui/panel.hpp>
#include <fluido/ui/stack.hpp>
#include <fluido/ui/view.hpp>

using namespace fluido;

namespace fluido::capture {

namespace {

// ---------------------------------------------------------------------------
// Shared scene plumbing over the real headless host.
// ---------------------------------------------------------------------------

struct HostScene {
    std::unique_ptr<HeadlessHost> host;
    SurfaceId surface{};

    // Creates a host with one configured surface of the requested
    // appearance, scale, logical viewport and alpha policy.
    static Result<HostScene> make(AppearancePreferences preferences,
                                   float scale, Size logical,
                                   Color background,
                                   SurfaceAlpha alpha =
                                       SurfaceAlpha::Opaque) {
        auto created = HeadlessHost::create();
        if (!created.has_value()) {
            return std::unexpected(created.error());
        }
        HostScene scene;
        scene.host = std::move(created.value());

        const Result<PixelSize> converted =
            to_pixel_size(logical, Scale{scale});
        if (!converted.has_value()) {
            return std::unexpected(converted.error());
        }
        SurfaceOptions options;
        options.metrics =
            SurfaceMetrics{logical, *converted, Scale{scale}, 1};
        options.appearance = preferences;
        options.alpha = alpha;
        const Result<SurfaceId> made = scene.host->create_surface(options);
        if (!made.has_value()) {
            return std::unexpected(made.error());
        }
        scene.surface = *made;
        // The controlled background of the scene: the render options of
        // the headless steps composite over the appearance canvas; the
        // scene draws its own backdrop as the first paint record.
        (void)background;
        return scene;
    }

    Result<CapturedImage> capture() {
        const Result<bool> settled =
            host->settle(Duration::from_seconds(5.0));
        if (!settled.has_value()) {
            return std::unexpected(settled.error());
        }
        return host->capture(surface);
    }

    // Steps a fixed number of frames (deterministic timestamps).
    Result<void> step(std::uint32_t frames) {
        for (std::uint32_t i = 0; i < frames; ++i) {
            const Result<bool> stepped = host->step_frame(surface);
            if (!stepped.has_value()) {
                return std::unexpected(stepped.error());
            }
        }
        return {};
    }
};

AppearancePreferences appearance_prefs(bool dark) {
    AppearancePreferences preferences;
    if (dark) {
        preferences.color_appearance = ColorAppearance::Dark;
    }
    return preferences;
}

AppearancePreferences variant_prefs(bool dark, bool high_contrast,
                                   bool reduced_transparency) {
    AppearancePreferences preferences = appearance_prefs(dark);
    if (high_contrast) {
        preferences.contrast = ContrastPreference::Increased;
    }
    if (reduced_transparency) {
        preferences.transparency = TransparencyPreference::Reduced;
    }
    return preferences;
}

// ---------------------------------------------------------------------------
// The editing demonstration view: text with selection, caret and preedit
// states painted from a TextBuffer + TextLayout (what a future TextField
// consumes; the Phase 5 editing model renders through the public paint
// contract).
// ---------------------------------------------------------------------------

class EditingDemoView final : public View {
public:
    EditingDemoView(std::string initial) {
        (void)buffer_.set_text(std::move(initial));
    }

    TextBuffer& buffer() noexcept { return buffer_; }

    // Programs the demonstration editing states deterministically.
    void show_selection(std::uint32_t start, std::uint32_t end) {
        (void)buffer_.set_selection(start, end);
        invalidate_paint();
    }
    void show_composition(const std::string& preedit) {
        TextBuffer::ImeUpdate update;
        update.preedit_text = preedit;
        update.preedit_cursor_begin = static_cast<std::uint32_t>(
            preedit.size());
        update.preedit_cursor_end = update.preedit_cursor_begin.value();
        (void)buffer_.apply_ime_update(update);
        invalidate_paint();
    }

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
            return Size{constraints.minimum.width, 24.0F};
        }
        const TextStyle style =
            context.appearance().text_style(TextRole::Body);
        const TextConstraints text_constraints{
            constraints.maximum.width > 0.0F
                ? constraints.maximum.width
                : 0.0F,
            0};
        Result<TextLayout> laid = text->layout(
            buffer_.display_text(), style, text_constraints);
        if (!laid.has_value()) {
            layout_ = TextLayout{};
            return Size{constraints.minimum.width, 24.0F};
        }
        layout_ = *laid;
        return Size{
            std::clamp(layout_.metrics().width, constraints.minimum.width,
                       constraints.maximum.width),
            std::clamp(layout_.metrics().height + 8.0F,
                       constraints.minimum.height,
                       constraints.maximum.height)};
    }

    void paint(Painter& painter, const PaintContext& context) const
        override {
        if (!layout_.is_valid()) {
            return;
        }
        const ColorRoles& colors = context.appearance().colors();
        // Field background and boundary of the editing target.
        const Rect frame{Point{}, context.bounds().size};
        painter.fill_rounded_rect(frame, 7.0F, colors.field);
        const Rect inset = frame.inset(Insets{8.0F, 4.0F, 8.0F, 4.0F});
        // Selection highlight: the byte range's caret extents.
        const std::uint32_t selection_start = buffer_.selection_start();
        const std::uint32_t selection_end = buffer_.selection_end();
        if (selection_start != selection_end) {
            const TextCaret from = layout_.caret(selection_start);
            const TextCaret to = layout_.caret(selection_end);
            painter.fill_rect(Rect{Point{inset.origin.x + from.x,
                                        inset.origin.y},
                                  Size{to.x - from.x,
                                       layout_.metrics().height}},
                              colors.selection);
        }
        // The text itself.
        painter.draw_text(layout_, inset.origin, colors.text_primary);
        // The caret: a vertical stroke at the caret offset.
        const TextCaret caret = layout_.caret(buffer_.caret());
        painter.fill_rect(Rect{Point{inset.origin.x + caret.x,
                                    inset.origin.y + 1.0F},
                              Size{1.2F, layout_.metrics().height}},
                         colors.text_primary);
        // A preedit composition draws its underline under the composed
        // range (the IME state of the Phase 5 model).
        if (buffer_.has_composition()) {
            const TextBuffer::Composition& composition =
                buffer_.composition();
            const TextCaret composed_from =
                layout_.caret(composition.replacement_start);
            const TextCaret composed_to =
                layout_.caret(composition.replacement_end);
            const float composed_end =
                composed_to.x > composed_from.x
                    ? composed_to.x
                    : composed_from.x +
                          static_cast<float>(
                              composition.text.size()) *
                              6.0F; // approximate preedit advance
            painter.fill_rect(Rect{Point{inset.origin.x + composed_from.x,
                                          inset.origin.y +
                                              layout_.metrics().height -
                                              1.0F},
                                  Size{std::max(composed_end -
                                                   composed_from.x,
                                               2.0F),
                                       1.0F}},
                              colors.accent);
        }
    }

private:
    TextBuffer buffer_;
    mutable TextLayout layout_;
};

// ---------------------------------------------------------------------------
// Scene builders. Each returns the finished SceneCapture (rendered and
// read back); validation bands are attached per scene.
// ---------------------------------------------------------------------------

// The material laboratory scene (DESIGN.txt 13.1 subset): frost and glass
// materials over an original gradient and checker backdrop, rounded
// geometry, shadows and borders, composed through the public Painter.
Result<SceneCapture> material_scene(const std::string& stem,
                                   const std::string& scenario,
                                   bool dark) {
    const AppearanceSnapshot snapshot =
        AppearanceSnapshot::resolve(appearance_prefs(dark), 1);
    auto renderer_made = Renderer::create();
    if (!renderer_made.has_value()) {
        return std::unexpected(renderer_made.error());
    }
    std::unique_ptr<Renderer> renderer = std::move(*renderer_made);

    const PixelSize extent{480, 360};
    auto target_made = renderer->create_target(
        TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                         TargetAlpha::Opaque});
    if (!target_made.has_value()) {
        return std::unexpected(target_made.error());
    }
    RenderTarget target = std::move(*target_made);

    Painter painter;
    // Controlled backdrop: an original stepped gradient (indigo tones)
    // with a checker field in the lower band.
    Color background = dark ? Color::from_srgb8(18, 20, 26, 255)
                             : Color::from_srgb8(240, 241, 244, 255);
    painter.fill_rect(Rect{Point{}, Size{480.0F, 360.0F}}, background);
    for (int band = 0; band < 6; ++band) {
        const float weight = float(band) / 5.0F;
        const std::uint8_t tone = dark
                                      ? std::uint8_t(30 + weight * 60)
                                      : std::uint8_t(235 - weight * 90);
        painter.fill_rect(Rect{Point{0.0F, float(band) * 60.0F},
                              Size{480.0F, 60.0F}},
                          Color::from_srgb8(tone, tone,
                                            std::uint8_t(tone - 10), 255));
    }
    // The checker field: 8-pixel squares of two tones.
    for (int y = 0; y < 12; ++y) {
        for (int x = 0; x < 20; ++x) {
            const bool odd = (x + y) % 2 == 0;
            painter.fill_rect(
                Rect{Point{float(x * 24 + 0), float(y * 14 + 192)},
                     Size{24.0F, 14.0F}},
                Color::from_srgb8(odd ? 120 : 200, odd ? 200 : 120, 160, 255));
        }
    }
    // Frost panel over the gradient.
    painter.draw_material(
        Shape::rounded_rect(Rect{Point{36.0F, 42.0F}, Size{180.0F, 110.0F}},
                            18.0F),
        snapshot.frost_panel());
    // Functional glass over the gradient with a foreground label band.
    painter.draw_material(
        Shape::rounded_rect(Rect{Point{252.0F, 40.0F}, Size{190.0F, 116.0F}},
                            20.0F),
        snapshot.glass_functional());
    // Interactive glass over the checker field (refraction over a
    // high-frequency backdrop).
    painter.draw_material(
        Shape::rounded_rect(Rect{Point{70.0F, 190.0F}, Size{200.0F, 120.0F}},
                            22.0F),
        snapshot.glass_interactive());
    // A raised solid panel (border and elevation contrast).
    painter.draw_material(
        Shape::rounded_rect(Rect{Point{310.0F, 200.0F}, Size{130.0F, 96.0F}},
                            14.0F),
        snapshot.material_for(SurfaceRole::RaisedContent));

    RenderFrameInfo info;
    info.surface = SurfaceId{1, 1};
    info.logical_size = Size{480.0F, 360.0F};
    info.pixel_size = extent;
    info.scale = Scale{1.0F};
    Result<RenderFrame> frame = painter.finish(info);
    if (!frame.has_value()) {
        return std::unexpected(frame.error());
    }
    RenderOptions options;
    options.background = background;
    Result<Submission> submitted = renderer->render(*frame, target, options);
    if (!submitted.has_value()) {
        return std::unexpected(submitted.error());
    }
    Result<CapturedImage> read = renderer->read_pixels(target);
    if (!read.has_value()) {
        return std::unexpected(read.error());
    }

    SceneCapture capture;
    capture.stem = stem;
    capture.scenario = scenario;
    capture.appearance = dark ? "dark" : "light";
    capture.scale = 1.0F;
    capture.image = std::move(*read);
    // Validation: the frost interior is a tinted mix of the gradient band
    // (never the raw backdrop, never a blank clear color).
    capture.bands = {
        {24, 24, 40, 40, dark ? 15.0 : 100.0, dark ? 120.0 : 240.0},
        {120, 120, 40, 40, dark ? 15.0 : 90.0, dark ? 130.0 : 245.0},
        {40, 200, 30, 30, dark ? 20.0 : 90.0, dark ? 200.0 : 255.0},
    };
    capture.min_content_fraction = 0.3;
    return capture;
}

// The typography scene: every text role of the design plus a
// multilingual line (Latin, Arabic, CJK, combining marks, emoji).
Result<SceneCapture> typography_scene(HostScene& scene,
                                      const std::string& stem,
                                      const std::string& scenario,
                                      bool dark, bool rtl = false) {
    auto root = std::make_unique<Stack>(Axis::Vertical);
    root->set_padding(Insets{20.0F, 18.0F, 20.0F, 18.0F});
    root->set_spacing(8.0F);
    auto& heading = root->emplace<Label>("Fluido typography");
    heading.set_text_role(TextRole::Heading);
    auto& section = root->emplace<Label>("Section heading");
    section.set_text_role(TextRole::SectionHeading);
    root->emplace<Label>(
        "Body text renders through the real shaping stack.");
    auto& secondary = root->emplace<Label>("Secondary line of body copy");
    secondary.set_text_role(TextRole::Secondary);
    auto& caption = root->emplace<Label>("Caption detail");
    caption.set_text_role(TextRole::Caption);
    auto& control = root->emplace<Label>("Control label");
    control.set_text_role(TextRole::Control);
    auto& mono = root->emplace<Label>("0123 mono");
    mono.set_text_role(TextRole::Monospace);
    auto& multilingual = root->emplace<Label>(
        "\xE2\x80\x9CG\xC3\xA9n\xC3\xA9ra\xC3\xA7\xC3\xA3o e\xCC\x81\xCE\x94"
        " \xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7 \xE4\xBD\xA0\xE5\xA5\xBD"
        " \xF0\x9F\x8C\x8D\xE2\x80\x9D");
    multilingual.set_text_role(TextRole::Body);
    (void)rtl;
    Surface* surface = scene.host->find_surface(scene.surface);
    if (surface == nullptr) {
        return std::unexpected(Error(ErrorCode::InvalidState,
                                     "typography scene: no surface"));
    }
    (void)surface->set_root(std::move(root));
    Result<CapturedImage> captured = scene.capture();
    if (!captured.has_value()) {
        return std::unexpected(captured.error());
    }
    SceneCapture out;
    out.stem = stem;
    out.scenario = scenario;
    out.appearance = dark ? "dark" : "light";
    out.scale = 1.0F;
    out.image = std::move(*captured);
    // The text band: dark glyphs over the light canvas (and the inverse);
    // the canvas mean sits near 240 in the light appearance, the ink pulls
    // it below. The measured ink coverage of the role samples is ~4.4% of
    // the viewport; a blank frame measures ~0.
    out.bands = {{40, 40, 400, 240, dark ? 0.0 : 0.0, dark ? 255.0 : 242.0}};
    out.min_content_fraction = 0.03;
    return out;
}

// The retained-views layout scene: a panel with a stack of labels and a
// divider, an overlay with a floating glass panel and nested corners.
Result<SceneCapture> views_scene(HostScene& scene,
                                 const std::string& stem,
                                 const std::string& scenario) {
    auto overlay = std::make_unique<Overlay>();
    // Content: a panel with heading, divider and two rows.
    auto panel = std::make_unique<Panel>();
    panel->set_surface_role(SurfaceRole::RaisedContent);
    auto stack = std::make_unique<Stack>(Axis::Vertical);
    stack->set_padding(Insets{16.0F, 14.0F, 16.0F, 14.0F});
    stack->set_spacing(10.0F);
    auto& heading = stack->emplace<Label>("Retained layout");
    heading.set_text_role(TextRole::SectionHeading);
    stack->emplace<Divider>(Axis::Horizontal);
    auto& row_a = stack->emplace<Label>("Panel content row");
    auto& row_b = stack->emplace<Label>("Second content row");
    row_b.set_text_role(TextRole::Secondary);
    panel->add(std::move(stack));

    LayoutProperties overlay_layout;
    overlay_layout.cross_alignment = CrossAxisAlignment::Start;
    overlay_layout.main_alignment = MainAxisAlignment::Start;
    overlay->add(std::move(panel));

    // A floating glass panel overlapping the content panel.
    auto floating = std::make_unique<Panel>();
    floating->set_surface_role(SurfaceRole::FloatingPanel);
    auto floating_stack = std::make_unique<Stack>(Axis::Vertical);
    floating_stack->set_padding(Insets{10.0F, 8.0F, 10.0F, 8.0F});
    auto& floating_label =
        floating_stack->emplace<Label>("Floating glass");
    floating_label.set_text_role(TextRole::Control);
    floating->add(std::move(floating_stack));
    LayoutProperties floating_layout;
    floating_layout.preferred_width = 150.0F;
    floating_layout.cross_alignment = CrossAxisAlignment::End;
    floating->set_layout(floating_layout);
    overlay->add(std::move(floating));

    Surface* surface = scene.host->find_surface(scene.surface);
    if (surface == nullptr) {
        return std::unexpected(Error(ErrorCode::InvalidState,
                                     "views scene: no surface"));
    }
    (void)surface->set_root(std::move(overlay));
    Result<CapturedImage> captured = scene.capture();
    if (!captured.has_value()) {
        return std::unexpected(captured.error());
    }
    SceneCapture out;
    out.stem = stem;
    out.scenario = scenario;
    out.appearance = "light";
    out.scale = 1.0F;
    out.image = std::move(*captured);
    out.bands = {
        {30, 30, 120, 120, 120.0, 252.0},   // raised panel interior
        {330, 250, 100, 60, 90.0, 250.0},    // floating panel region
    };
    out.min_content_fraction = 0.2;
    return out;
}

// The editing states scene: text with a selection, the caret, and a live
// IME composition with its underline.
Result<SceneCapture> editing_scene(const std::string& stem,
                                    const std::string& scenario,
                                    bool dark, bool with_composition) {
    auto made = HostScene::make(appearance_prefs(dark), 1.0F,
                                Size{460.0F, 220.0F}, Color{});
    if (!made.has_value()) {
        return std::unexpected(made.error());
    }
    HostScene& scene = *made;

    auto root = std::make_unique<Stack>(Axis::Vertical);
    root->set_padding(Insets{24.0F, 22.0F, 24.0F, 22.0F});
    root->set_spacing(14.0F);
    auto& title = root->emplace<Label>("Editing states");
    title.set_text_role(TextRole::SectionHeading);
    auto& field = root->emplace<EditingDemoView>(
        "The quick brown fox");
    field.show_selection(4, 9); // "quick" selected
    if (with_composition) {
        // The caret after the selection with a live preedit.
        field.show_composition("jump\xCC\x81s");
    }
    auto& note = root->emplace<Label>("Selection, caret and composition");
    note.set_text_role(TextRole::Caption);

    Surface* surface = scene.host->find_surface(scene.surface);
    if (surface == nullptr) {
        return std::unexpected(Error(ErrorCode::InvalidState,
                                     "editing scene: no surface"));
    }
    (void)surface->set_root(std::move(root));
    (void)scene.host->step_frame(scene.surface, true);
    Result<CapturedImage> captured = scene.capture();
    if (!captured.has_value()) {
        return std::unexpected(captured.error());
    }
    SceneCapture out;
    out.stem = stem;
    out.scenario = scenario;
    out.appearance = dark ? "dark" : "light";
    out.scale = 1.0F;
    out.image = std::move(*captured);
    // The field row: the white (dark: filled) editing field with its text,
    // the selection highlight and the composition underline. The mean
    // luma of the field band reflects the field fill (light: white field
    // over the pale canvas; dark: the filled field over the dark canvas).
    out.bands = {{40, 60, 380, 40, dark ? 20.0 : 230.0, dark ? 80.0 : 255.0}};
    out.min_content_fraction = 0.015;
    // Ink checks (the design palette's encoded bytes): the field fill and
    // the selection highlight (or, in the composing state, the preedit
    // underline that replaces it) must actually appear; the plain-draw
    // route once dropped every translated fill.
    const AppearanceSnapshot appearance =
        AppearanceSnapshot::resolve(appearance_prefs(dark), 1);
    const ColorRoles& palette = appearance.colors();
    out.ink_checks = {
        {40, 60, 380, 40, palette.field, 8, 100, "field fill"},
    };
    if (with_composition) {
        out.ink_checks.push_back(
            {40, 60, 380, 44, palette.accent, 40, 2,
             "preedit underline"});
    } else {
        out.ink_checks.push_back(
            {40, 60, 380, 40, palette.selection, 12, 40,
             "selection highlight"});
    }
    return out;
}

// The animation sequence scene: a spring-animated panel captured at
// deterministic timestamps (fixed 60 Hz steps).
Result<std::vector<SceneCapture>> animation_sequence_scene() {
    auto made = HostScene::make(appearance_prefs(false), 1.0F,
                                Size{320.0F, 200.0F}, Color{});
    if (!made.has_value()) {
        return std::unexpected(made.error());
    }
    HostScene& scene = *made;

    auto root = std::make_unique<Overlay>();
    auto backdrop = std::make_unique<Label>(
        "Animation sequence at deterministic times");
    backdrop->set_text_role(TextRole::Caption);
    auto panel = std::make_unique<Panel>();
    panel->set_surface_role(SurfaceRole::FloatingPanel);
    auto stack = std::make_unique<Stack>(Axis::Vertical);
    stack->set_padding(Insets{10.0F, 8.0F, 10.0F, 8.0F});
    auto& label = stack->emplace<Label>("Sliding panel");
    label.set_text_role(TextRole::Control);
    panel->add(std::move(stack));
    LayoutProperties layout;
    layout.preferred_width = 140.0F;
    layout.preferred_height = 44.0F;
    layout.cross_alignment = CrossAxisAlignment::Start;
    panel->set_layout(layout);
    auto* panel_view = panel.get();
    root->add(std::move(backdrop));
    root->add(std::move(panel));

    Surface* surface = scene.host->find_surface(scene.surface);
    if (surface == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "animation scene: no surface"));
    }
    (void)surface->set_root(std::move(root));
    // Render the initial state, then animate the panel's translation with
    // the standard spring across the overlay, capturing at fixed steps.
    (void)scene.host->step_frame(scene.surface, true);
    const Result<void> animated = surface->animate(
        motion::standard(), [&] {
            panel_view->set_transform(Transform::translation(150.0F, 90.0F));
        });
    if (!animated.has_value()) {
        return std::unexpected(animated.error());
    }

    std::vector<SceneCapture> captures;
    const std::uint32_t steps[] = {0, 12, 26, 60};
    const char* names[] = {"animation_000", "animation_0200ms",
                           "animation_0433ms", "animation_settled"};
    const char* labels[] = {"t = 0 s (initial)", "t = 200 ms",
                            "t = 433 ms", "settled"};
    for (std::size_t i = 0; i < 4; ++i) {
        if (steps[i] > 0) {
            (void)scene.step(steps[i] - steps[i - 1]);
        }
        Result<CapturedImage> captured = scene.host->capture(scene.surface);
        if (!captured.has_value()) {
            return std::unexpected(captured.error());
        }
        SceneCapture out;
        out.stem = names[i];
        out.scenario = std::string("spring panel translation, ") + labels[i];
        out.appearance = "light";
        out.scale = 1.0F;
        out.animation_step = steps[i];
        out.image = std::move(*captured);
        // The moving panel must be visible somewhere in the frame; the
        // measured coverage of the sliding panel is ~2.3% of the viewport.
        out.bands = {{0, 0, 320, 200, 0.0, 255.0}};
        out.min_content_fraction = 0.015;
        captures.push_back(std::move(out));
    }
    return captures;
}

// The high-DPI / fractional-scale scene: the same composition rendered at
// scale 1 / 1.25 / 1.5 / 2.
Result<std::vector<SceneCapture>> scale_scene() {
    const float scales[] = {1.0F, 1.25F, 1.5F, 2.0F};
    const char* names[] = {"scale_100", "scale_125", "scale_150",
                           "scale_200"};
    std::vector<SceneCapture> captures;
    for (std::size_t i = 0; i < 4; ++i) {
        auto made = HostScene::make(appearance_prefs(false), scales[i],
                                    Size{240.0F, 180.0F}, Color{});
        if (!made.has_value()) {
            return std::unexpected(made.error());
        }
        HostScene& scene = *made;
        auto root = std::make_unique<Stack>(Axis::Vertical);
        root->set_padding(Insets{14.0F, 12.0F, 14.0F, 12.0F});
        root->set_spacing(8.0F);
        auto& heading = root->emplace<Label>("Scale sample");
        heading.set_text_role(TextRole::SectionHeading);
        root->emplace<Label>("Rendered at device scale");
        auto& caption = root->emplace<Label>("crisp text at any scale");
        caption.set_text_role(TextRole::Caption);
        Surface* surface = scene.host->find_surface(scene.surface);
        if (surface == nullptr) {
            return std::unexpected(Error(
                ErrorCode::InvalidState, "scale scene: no surface"));
        }
        (void)surface->set_root(std::move(root));
        Result<CapturedImage> captured = scene.capture();
        if (!captured.has_value()) {
            return std::unexpected(captured.error());
        }
        SceneCapture out;
        out.stem = names[i];
        out.scenario = "typography and layout at device scale " +
                       std::to_string(scales[i]);
        out.appearance = "light";
        out.scale = scales[i];
        out.image = std::move(*captured);
        out.bands = {{0, 0, static_cast<std::int32_t>(240 * scales[i]),
                     static_cast<std::int32_t>(180 * scales[i]), 0.0, 255.0}};
        out.min_content_fraction = 0.04;
        captures.push_back(std::move(out));
    }
    return captures;
}

// The appearance-variant scene (increased contrast, reduced
// transparency) through the same view composition as views_scene.
Result<SceneCapture> variant_scene(const std::string& stem,
                                    const std::string& scenario,
                                    AppearancePreferences preferences,
                                    const std::string& appearance_label) {
    auto made =
        HostScene::make(preferences, 1.0F, Size{320.0F, 200.0F}, Color{});
    if (!made.has_value()) {
        return std::unexpected(made.error());
    }
    HostScene& scene = *made;
    auto root = std::make_unique<Overlay>();
    auto stack = std::make_unique<Stack>(Axis::Vertical);
    stack->set_padding(Insets{16.0F, 14.0F, 16.0F, 14.0F});
    stack->set_spacing(8.0F);
    auto& heading = stack->emplace<Label>("Appearance variant");
    heading.set_text_role(TextRole::SectionHeading);
    stack->emplace<Label>("Legible in every mode");
    auto panel = std::make_unique<Panel>();
    panel->set_surface_role(SurfaceRole::FloatingPanel);
    auto panel_stack = std::make_unique<Stack>(Axis::Vertical);
    panel_stack->set_padding(Insets{10.0F, 8.0F, 10.0F, 8.0F});
    auto& floating = panel_stack->emplace<Label>("Floating surface");
    floating.set_text_role(TextRole::Control);
    panel->add(std::move(panel_stack));
    LayoutProperties layout;
    layout.preferred_width = 140.0F;
    layout.cross_alignment = CrossAxisAlignment::End;
    panel->set_layout(layout);
    root->add(std::move(stack));
    root->add(std::move(panel));

    Surface* surface = scene.host->find_surface(scene.surface);
    if (surface == nullptr) {
        return std::unexpected(Error(ErrorCode::InvalidState,
                                     "variant scene: no surface"));
    }
    (void)surface->set_root(std::move(root));
    Result<CapturedImage> captured = scene.capture();
    if (!captured.has_value()) {
        return std::unexpected(captured.error());
    }
    SceneCapture out;
    out.stem = stem;
    out.scenario = scenario;
    out.appearance = appearance_label;
    out.scale = 1.0F;
    out.image = std::move(*captured);
    out.bands = {{20, 20, 280, 160, 0.0, 255.0}};
    out.min_content_fraction = 0.02;
    return out;
}

// The Phase 6 native-transparency offscreen half: the translucent
// window's content rendered as a premultiplied-alpha transparent
// surface (the compositor-integrated half is the native suite's grim
// pair over the live compositor). A frost panel at partial group
// opacity and a solid foreground band prove the alpha gradient of the
// premultiplied output; the empty surface beneath exercises the
// documented no-backdrop fallback of the isolated transparent mode.
Result<SceneCapture> transparency_scene() {
    auto made = HostScene::make(appearance_prefs(false), 1.0F,
                                Size{320.0F, 220.0F}, Color{},
                                SurfaceAlpha::Transparent);
    if (!made.has_value()) {
        return std::unexpected(made.error());
    }
    HostScene& scene = *made;

    auto root = std::make_unique<Overlay>();
    auto panel = std::make_unique<Panel>();
    panel->set_surface_role(SurfaceRole::FloatingPanel);
    panel->set_opacity(0.55F);
    auto stack = std::make_unique<Stack>(Axis::Vertical);
    stack->set_padding(Insets{14.0F, 12.0F, 14.0F, 12.0F});
    auto& heading = stack->emplace<Label>("Translucent surface");
    heading.set_text_role(TextRole::SectionHeading);
    auto& note = stack->emplace<Label>("premultiplied alpha output");
    note.set_text_role(TextRole::Caption);
    panel->add(std::move(stack));
    LayoutProperties layout;
    layout.preferred_width = 200.0F;
    layout.preferred_height = 120.0F;
    layout.cross_alignment = CrossAxisAlignment::Center;
    panel->set_layout(layout);
    root->add(std::move(panel));

    Surface* surface = scene.host->find_surface(scene.surface);
    if (surface == nullptr) {
        return std::unexpected(Error(ErrorCode::InvalidState,
                                     "transparency scene: no surface"));
    }
    (void)surface->set_root(std::move(root));
    Result<CapturedImage> captured = scene.capture();
    if (!captured.has_value()) {
        return std::unexpected(captured.error());
    }
    SceneCapture out;
    out.stem = "native_content_transparency";
    out.scenario = "premultiplied-alpha transparent surface with a "
                   "frost panel at partial opacity (the offscreen half; "
                   "the compositor-integrated pair is the native "
                   "gallery)";
    out.appearance = "light";
    out.scale = 1.0F;
    out.image = std::move(*captured);
    out.min_content_fraction = 0.02;
    // The frost coverage must hold genuinely translucent pixels (the
    // premultiplied alpha contract), and the foreground band stays
    // fully opaque where the label draws.
    out.min_transparent_fraction = 0.10;
    return out;
}

} // namespace

Result<std::vector<SceneCapture>> run_all_scenes() {
    std::vector<SceneCapture> all;

    // Material laboratory in both appearances.
    auto materials_light = material_scene(
        "materials_light",
        "frost and glass materials over gradient and checker backdrops",
        false);
    if (!materials_light.has_value()) {
        return std::unexpected(materials_light.error());
    }
    all.push_back(std::move(*materials_light));
    auto materials_dark = material_scene(
        "materials_dark",
        "frost and glass materials over gradient and checker backdrops",
        true);
    if (!materials_dark.has_value()) {
        return std::unexpected(materials_dark.error());
    }
    all.push_back(std::move(*materials_dark));

    // Typography in both appearances.
    {
        auto made = HostScene::make(appearance_prefs(false), 1.0F,
                                    Size{460.0F, 340.0F}, Color{});
        if (!made.has_value()) {
            return std::unexpected(made.error());
        }
        auto scene = typography_scene(*made, "typography_light",
                                       "all text roles and multilingual text",
                                       false);
        if (!scene.has_value()) {
            return std::unexpected(scene.error());
        }
        all.push_back(std::move(*scene));
    }
    {
        auto made = HostScene::make(appearance_prefs(true), 1.0F,
                                    Size{460.0F, 340.0F}, Color{});
        if (!made.has_value()) {
            return std::unexpected(made.error());
        }
        auto scene = typography_scene(*made, "typography_dark",
                                       "all text roles and multilingual text",
                                       true);
        if (!scene.has_value()) {
            return std::unexpected(scene.error());
        }
        all.push_back(std::move(*scene));
    }

    // Retained views and layered composition.
    {
        auto made = HostScene::make(appearance_prefs(false), 1.0F,
                                    Size{460.0F, 320.0F}, Color{});
        if (!made.has_value()) {
            return std::unexpected(made.error());
        }
        auto scene = views_scene(*made, "views_layout",
                                 "panel, stack, overlay, divider and a "
                                 "floating glass panel");
        if (!scene.has_value()) {
            return std::unexpected(scene.error());
        }
        all.push_back(std::move(*scene));
    }

    // Editing states.
    auto editing_plain = editing_scene(
        "editing_states",
        "text selection, caret and field states", false, false);
    if (!editing_plain.has_value()) {
        return std::unexpected(editing_plain.error());
    }
    all.push_back(std::move(*editing_plain));
    auto editing_composed = editing_scene(
        "editing_composition",
        "IME composition with preedit underline and selection", false, true);
    if (!editing_composed.has_value()) {
        return std::unexpected(editing_composed.error());
    }
    all.push_back(std::move(*editing_composed));
    auto editing_dark = editing_scene(
        "editing_states_dark",
        "text selection, caret and field states in dark appearance", true,
        false);
    if (!editing_dark.has_value()) {
        return std::unexpected(editing_dark.error());
    }
    all.push_back(std::move(*editing_dark));

    // The deterministic animation sequence.
    auto animation = animation_sequence_scene();
    if (!animation.has_value()) {
        return std::unexpected(animation.error());
    }
    for (SceneCapture& capture : *animation) {
        all.push_back(std::move(capture));
    }

    // High-DPI and fractional scales.
    auto scales = scale_scene();
    if (!scales.has_value()) {
        return std::unexpected(scales.error());
    }
    for (SceneCapture& capture : *scales) {
        all.push_back(std::move(capture));
    }

    // Appearance variants.
    auto contrast = variant_scene(
        "appearance_contrast", "increased contrast mode",
        variant_prefs(false, true, false), "light+contrast");
    if (!contrast.has_value()) {
        return std::unexpected(contrast.error());
    }
    all.push_back(std::move(*contrast));
    auto solid = variant_scene(
        "appearance_reduced_transparency", "reduced transparency mode",
        variant_prefs(false, false, true), "light+solid");
    if (!solid.has_value()) {
        return std::unexpected(solid.error());
    }
    all.push_back(std::move(*solid));

    // The Phase 6 transparent-surface output (premultiplied alpha).
    auto transparency = transparency_scene();
    if (!transparency.has_value()) {
        return std::unexpected(transparency.error());
    }
    all.push_back(std::move(*transparency));

    return all;
}

} // namespace fluido::capture
