// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <string>

#include <fluido/text/text_layout.hpp>
#include <fluido/text/text_style.hpp>
#include <fluido/ui/view.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// A text label (DESIGN.txt section 5): one semantic text role, wrapping
// under the measured width, the width-dependent height computed from the
// same immutable layout the paint draws. Measurement and drawing share
// one TextLayout per (text, style, width).
class FLUIDO_API Label : public View {
public:
    FLUIDO_API explicit Label(std::string text);
    FLUIDO_API ~Label() override;

    FLUIDO_API void set_text(std::string text);
    FLUIDO_API void set_text_role(TextRole role);
    FLUIDO_API const std::string& text() const noexcept;
    FLUIDO_API TextRole text_role() const noexcept;

    // The label's baseline is its laid-out text ascent.
    FLUIDO_API float content_baseline() const noexcept override;

protected:
    FLUIDO_API Size measure(const Constraints& constraints,
                           const LayoutContext& context) override;
    FLUIDO_API void arrange(const Rect& rect,
                           const LayoutContext& context) override;
    FLUIDO_API void paint(Painter& painter,
                          const PaintContext& context) const override;
    // The label's semantic node: role Text (or the explicit override)
    // named by the label's text.
    FLUIDO_API void describe_accessibility(
        AccessibilityBuilder& builder) const override;

private:
    std::string text_;
    TextRole role_ = TextRole::Body;
    // The layout of (text, style, width); measurement and drawing share it.
    TextLayout layout_;
};

} // namespace fluido
