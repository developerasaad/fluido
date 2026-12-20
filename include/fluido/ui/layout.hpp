// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>

#include <fluido/appearance/appearance.hpp>
#include <fluido/foundation/geometry.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

class TextSystem;
class View;
class ViewTree;

// Layout main axis of a Stack.
enum class Axis : std::uint8_t {
    Horizontal,
    Vertical,
};

// Cross-axis placement of a child inside the parent's content area.
enum class CrossAxisAlignment : std::uint8_t {
    Start,
    Center,
    End,
    Stretch,
};

// Main-axis placement when free space remains (non-flex children).
enum class MainAxisAlignment : std::uint8_t {
    Start,
    Center,
    End,
    SpaceBetween,
};

// Per-view layout requests carried by LayoutProperties
// (ARCHITECTURE.txt section 4.2): explicit minimum/preferred/maximum
// sizes, content padding, cross alignment, flex weights and the optional
// baseline participation.
struct LayoutProperties {
    // Explicit sizes; empty optionals defer to the view's measurement.
    std::optional<float> min_width;
    std::optional<float> min_height;
    std::optional<float> preferred_width;
    std::optional<float> preferred_height;
    std::optional<float> max_width;
    std::optional<float> max_height;
    Insets padding{};
    CrossAxisAlignment cross_alignment = CrossAxisAlignment::Stretch;
    MainAxisAlignment main_alignment = MainAxisAlignment::Start;
    // Flex participation: share of free (or owed) main-axis space.
    float flex_grow = 0.0F;
    float flex_shrink = 0.0F;
    // Baseline alignment of this child inside the parent's content.
    bool align_baseline = false;

    FLUIDO_API bool is_valid() const noexcept;
};

// Measurement constraints handed down the tree: minimum and maximum
// extents in logical units. Unbounded axes use the +infinity maximum;
// normalization clamps minimums to maximums and rejects invalid values
// (the layout engine owns normalization, ARCHITECTURE.txt section 4.2).
struct Constraints {
    Size minimum{};
    Size maximum{};

    FLUIDO_API static Constraints unbounded() noexcept;

    // A constraints value usable for measurement: finite, nonnegative,
    // minimum clamped inside the maximum.
    FLUIDO_API bool is_valid() const noexcept;

    // Constraints narrowed by an explicit size box (the content area
    // a parent hands a child).
    FLUIDO_API Constraints narrowed(const Size& size) const noexcept;
    // Constraints after removing padding from a content rect.
    FLUIDO_API Constraints inset(const Insets& padding) const noexcept;

    friend bool operator==(const Constraints& a,
                           const Constraints& b) noexcept;
    friend bool operator!=(const Constraints& a, const Constraints& b) noexcept {
        return !(a == b);
    }
};

// The context of one measure/arrange pass (ARCHITECTURE.txt section 5.4):
// the effective layout direction, the device scale of the surface and the
// surface's text service. Containers measure and arrange children through
// its measure_child/arrange_child, the checked access path to another
// view's protected layout operations.
class LayoutContext {
public:
    // Measures one child view under the constraints (a second measurement
    // of an unchanged child is allowed; caching is a later optimization).
    [[nodiscard]] FLUIDO_API Size measure_child(
        View& child, const Constraints& constraints) const;
    // Assigns the child's final bounds in the parent's coordinate space.
    FLUIDO_API void arrange_child(View& child, const Rect& rect) const;

    FLUIDO_API LayoutDirection direction() const noexcept;
    FLUIDO_API float scale() const noexcept;
    FLUIDO_API TextSystem* text_system() const noexcept;
    // The resolved appearance of the layout pass (text styles, density
    // and direction inputs for measurement).
    FLUIDO_API const AppearanceSnapshot& appearance() const noexcept;

private:
    friend class ViewTree;
    FLUIDO_API LayoutContext(ViewTree* tree, LayoutDirection direction,
                             float scale, TextSystem* text,
                             const AppearanceSnapshot* appearance);

    ViewTree* tree_ = nullptr;
    LayoutDirection direction_ = LayoutDirection::Ltr;
    float scale_ = 1.0F;
    TextSystem* text_ = nullptr;
    const AppearanceSnapshot* appearance_ = nullptr;
};

// Normalizes raw padding/alignment properties into the finite nonnegative
// values the algorithms use.
FLUIDO_API Insets normalized_padding(const Insets& padding) noexcept;

} // namespace fluido
