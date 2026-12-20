// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <algorithm>
#include <cmath>
#include <limits>

#include <fluido/ui/layout.hpp>

#include "tree.hpp"

namespace fluido {

namespace {

constexpr float kUnbounded = std::numeric_limits<float>::max();

bool size_finite(const Size& size) noexcept {
    return size.is_valid() && size.width < kUnbounded &&
           size.height < kUnbounded;
}

} // namespace

Constraints Constraints::unbounded() noexcept {
    Constraints result;
    result.maximum = Size{kUnbounded, kUnbounded};
    return result;
}

bool Constraints::is_valid() const noexcept {
    return size_finite(minimum) && maximum.is_valid() &&
           minimum.width <= maximum.width && minimum.height <= maximum.height;
}

Constraints Constraints::narrowed(const Size& size) const noexcept {
    Constraints result = *this;
    result.maximum.width = std::min(result.maximum.width, size.width);
    result.maximum.height = std::min(result.maximum.height, size.height);
    result.minimum.width = std::min(result.minimum.width,
                                    result.maximum.width);
    result.minimum.height = std::min(result.minimum.height,
                                      result.maximum.height);
    return result;
}

Constraints Constraints::inset(const Insets& padding) const noexcept {
    Constraints result = *this;
    result.maximum.width =
        std::max(0.0F, result.maximum.width - padding.horizontal());
    result.maximum.height =
        std::max(0.0F, result.maximum.height - padding.vertical());
    result.minimum.width =
        std::min(result.minimum.width, result.maximum.width);
    result.minimum.height =
        std::min(result.minimum.height, result.maximum.height);
    return result;
}

FLUIDO_API bool operator==(const Constraints& a,
                           const Constraints& b) noexcept {
    return a.minimum == b.minimum && a.maximum == b.maximum;
}

bool LayoutProperties::is_valid() const noexcept {
    const auto positive = [](const std::optional<float>& value) {
        return !value.has_value() ||
               (*value >= 0.0F && std::isfinite(*value));
    };
    const auto ordered = [](const std::optional<float>& low,
                            const std::optional<float>& high) {
        return !low.has_value() || !high.has_value() || *low <= *high;
    };
    return positive(min_width) && positive(min_height) &&
           positive(preferred_width) && positive(preferred_height) &&
           positive(max_width) && positive(max_height) &&
           ordered(min_width, max_width) && ordered(min_height, max_height) &&
           padding.is_valid() && flex_grow >= 0.0F &&
           std::isfinite(flex_grow) && flex_shrink >= 0.0F &&
           std::isfinite(flex_shrink);
}

Insets normalized_padding(const Insets& padding) noexcept {
    if (padding.is_valid()) {
        return padding;
    }
    return Insets{};
}

// --- LayoutContext -----------------------------------------------------------

LayoutContext::LayoutContext(ViewTree* tree, LayoutDirection direction,
                             float scale, TextSystem* text,
                             const AppearanceSnapshot* appearance)
    : tree_(tree),
      direction_(direction),
      scale_(scale),
      text_(text),
      appearance_(appearance) {}

LayoutDirection LayoutContext::direction() const noexcept {
    return direction_;
}

float LayoutContext::scale() const noexcept { return scale_; }

TextSystem* LayoutContext::text_system() const noexcept { return text_; }

const AppearanceSnapshot& LayoutContext::appearance() const noexcept {
    static const AppearanceSnapshot kDefault =
        AppearanceSnapshot::resolve(AppearancePreferences{}, 1);
    return appearance_ != nullptr ? *appearance_ : kDefault;
}

Size LayoutContext::measure_child(View& child,
                                  const Constraints& constraints) const {
    // The guarded child measurement entry (ARCHITECTURE.txt section 5.4):
    // normalized constraints, the child's view implementation, and the
    // visibility rules.
    if (!constraints.is_valid()) {
        return Size{};
    }
    Size result = child.measure(constraints, *this);
    if (!result.is_valid()) {
        return Size{};
    }
    // Explicit sizing of LayoutProperties (ARCHITECTURE.txt section 5.4):
    // the preferred size replaces the measured content size, and the
    // min/max box clamps the result together with the constraints.
    const LayoutProperties& properties = child.layout_properties();
    if (properties.preferred_width.has_value()) {
        result.width = *properties.preferred_width;
    }
    if (properties.preferred_height.has_value()) {
        result.height = *properties.preferred_height;
    }
    if (properties.min_width.has_value()) {
        result.width = std::max(result.width, *properties.min_width);
    }
    if (properties.min_height.has_value()) {
        result.height = std::max(result.height, *properties.min_height);
    }
    if (properties.max_width.has_value()) {
        result.width = std::min(result.width, *properties.max_width);
    }
    if (properties.max_height.has_value()) {
        result.height = std::min(result.height, *properties.max_height);
    }
    result.width = std::clamp(result.width, constraints.minimum.width,
                              constraints.maximum.width);
    result.height = std::clamp(result.height, constraints.minimum.height,
                                constraints.maximum.height);
    return result;
}

void LayoutContext::arrange_child(View& child, const Rect& rect) const {
    child.arrange(rect, *this);
}

} // namespace fluido
