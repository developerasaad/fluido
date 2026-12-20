// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The label (DESIGN.txt section 5): one semantic text role; measurement
// and drawing share the same immutable TextLayout per (text, style,
// width); the width-dependent height is recomputed at arrange when the
// handed width differs from the measured one.

#include <fluido/ui/label.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

#include "semantics_builder.hpp"
#include "tree.hpp"

#include <fluido/graphics/painter.hpp>

namespace fluido {

namespace {

// Semantic foreground color of one text role under the snapshot.
Color role_foreground(const AppearanceSnapshot& appearance, TextRole role) {
    const ColorRoles& colors = appearance.colors();
    switch (role) {
    case TextRole::Secondary:
    case TextRole::Caption:
        return colors.text_secondary;
    case TextRole::Monospace:
    case TextRole::Body:
    case TextRole::Heading:
    case TextRole::SectionHeading:
    case TextRole::Control:
    default:
        return colors.text_primary;
    }
}

} // namespace

Label::Label(std::string text) : text_(std::move(text)) {}

Label::~Label() = default;

void Label::set_text(std::string text) {
    if (text_ == text) {
        return;
    }
    text_ = std::move(text);
    layout_ = TextLayout{};
    invalidate_layout();
    // The accessible name follows the text.
    invalidate_accessibility();
}

void Label::set_text_role(TextRole role) {
    if (role_ == role) {
        return;
    }
    role_ = role;
    layout_ = TextLayout{};
    invalidate_layout();
}

const std::string& Label::text() const noexcept { return text_; }

TextRole Label::text_role() const noexcept { return role_; }

Size Label::measure(const Constraints& constraints,
                    const LayoutContext& context) {
    TextSystem* text_system = context.text_system();
    if (text_system == nullptr) {
        return Size{};
    }
    const TextStyle style = context.appearance().text_style(role_);
    const TextConstraints text_constraints{
        constraints.maximum.width > 0.0F
            ? constraints.maximum.width
            : 0.0F,
        0,
    };
    const TextDirectionFlag direction = context.direction() ==
                                                    LayoutDirection::Rtl
                                                ? TextDirectionFlag::Rtl
                                                : TextDirectionFlag::Ltr;
    Result<TextLayout> laid = text_system->layout(
        text_, style, text_constraints, direction);
    if (!laid.has_value()) {
        layout_ = TextLayout{};
        return Size{};
    }
    layout_ = *laid;
    const TextLayoutMetrics& metrics = layout_.metrics();
    return Size{
        std::clamp(metrics.width, constraints.minimum.width,
                   constraints.maximum.width),
        std::clamp(metrics.height, constraints.minimum.height,
                   constraints.maximum.height)};
}

void Label::arrange(const Rect& rect, const LayoutContext& context) {
    View::arrange(rect, context);
    TextSystem* text_system = context.text_system();
    if (text_system == nullptr) {
        return;
    }
    // Width-dependent height: re-layout at the arranged width when it
    // differs from the measured constraints width.
    const float arranged_width = rect.size.width;
    if (arranged_width > 0.0F && layout_.is_valid() &&
        arranged_width + 0.5F < layout_.metrics().width + 0.5F) {
        const TextStyle style = context.appearance().text_style(role_);
        const TextConstraints text_constraints{arranged_width, 0};
        const TextDirectionFlag direction = context.direction() ==
                                                    LayoutDirection::Rtl
                                                ? TextDirectionFlag::Rtl
                                                : TextDirectionFlag::Ltr;
        Result<TextLayout> relaid = text_system->layout(
            text_, style, text_constraints, direction);
        if (relaid.has_value()) {
            layout_ = *relaid;
        }
    }
}

void Label::paint(Painter& painter, const PaintContext& context) const {
    if (!layout_.is_valid()) {
        return;
    }
    painter.draw_text(
        layout_, Point{0.0F, 0.0F},
        role_foreground(context.appearance(), role_));
}

float Label::content_baseline() const noexcept {
    return layout_.is_valid() ? layout_.metrics().ascent
                              : bounds().size.height;
}

void Label::describe_accessibility(AccessibilityBuilder& builder) const {
    if (accessibility().decorative) {
        return;
    }
    SemanticDraft draft;
    draft.role = accessibility().role.value_or(SemanticRole::Text);
    // The accessible name defaults to the label's text (an explicit
    // name overrides it); the value carries the text content.
    draft.name = !accessibility().name.empty() ? accessibility().name
                                                : text_;
    draft.description = accessibility().description;
    draft.value_text = text_;
    builder.add_node(std::move(draft));
}

} // namespace fluido
