// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The linear stack layout (ARCHITECTURE.txt section 4.2): measurement of
// the visible children in insertion order, flex redistribution of the
// remaining space at arrange, semantic start/end under the effective
// direction, clipped overflow and baseline alignment.

#include <fluido/ui/stack.hpp>

#include <algorithm>
#include <cmath>

#include <fluido/graphics/painter.hpp>

namespace fluido {

namespace {

float main_extent(const Size& size, Axis axis) noexcept {
    return axis == Axis::Horizontal ? size.width : size.height;
}

float cross_extent(const Size& size, Axis axis) noexcept {
    return axis == Axis::Horizontal ? size.height : size.width;
}

} // namespace

Stack::Stack(Axis axis) : axis_(axis) {}

void Stack::set_spacing(float spacing) {
    if (spacing >= 0.0F && std::isfinite(spacing) && spacing != spacing_) {
        spacing_ = spacing;
        invalidate_layout();
    }
}

void Stack::set_padding(Insets padding) {
    if (padding.is_valid() && padding != padding_) {
        padding_ = padding;
        invalidate_layout();
    }
}

Axis Stack::axis() const noexcept { return axis_; }

float Stack::spacing() const noexcept { return spacing_; }

const Insets& Stack::padding() const noexcept { return padding_; }

Size Stack::measure(const Constraints& constraints,
                    const LayoutContext& context) {
    const Insets pad = normalized_padding(padding_);
    const Constraints content = constraints.inset(pad);
    if (!content.is_valid()) {
        return Size{};
    }
    float main_sum = 0.0F;
    float cross_max = 0.0F;
    std::size_t visible = 0;
    for (const std::unique_ptr<View>& child : children()) {
        if (child == nullptr || child->visibility() == Visibility::Hidden) {
            continue; // hidden children take no layout space
        }
        const Size measured = context.measure_child(*child, content);
        main_sum += main_extent(measured, axis_);
        cross_max = std::max(cross_max, cross_extent(measured, axis_));
        ++visible;
    }
    const float spacing_total =
        visible > 0 ? spacing_ * float(visible - 1) : 0.0F;
    const float main =
        main_sum + spacing_total +
        (axis_ == Axis::Horizontal ? pad.horizontal() : pad.vertical());
    const float cross =
        cross_max + (axis_ == Axis::Horizontal ? pad.vertical() : pad.horizontal());
    return Size{
        std::clamp(main, constraints.minimum.width, constraints.maximum.width),
        std::clamp(cross, constraints.minimum.height,
                    constraints.maximum.height)};
}

void Stack::arrange(const Rect& rect, const LayoutContext& context) {
    View::arrange(rect, context);
    const Insets pad = normalized_padding(padding_);
    const Rect content = rect.inset(pad);
    if (content.is_empty()) {
        return; // no space: children keep their previous bounds
    }
    const Constraints content_constraints =
        Constraints::unbounded().narrowed(content.size);
    const bool rtl = context.direction() == LayoutDirection::Rtl;

    // One measurement pass at the final content extent (width-dependent
    // content re-measures here, exactly once).
    struct Item {
        View* view = nullptr;
        float desired_main = 0.0F;
        float desired_cross = 0.0F;
        float grow = 0.0F;
        float shrink = 0.0F;
        CrossAxisAlignment cross = CrossAxisAlignment::Stretch;
        bool baseline = false;
    };
    std::vector<Item> items;
    float desired_total = 0.0F;
    float grow_total = 0.0F;
    float shrink_total = 0.0F;
    float baseline_max = 0.0F;
    bool any_baseline = false;
    for (const std::unique_ptr<View>& child : children()) {
        if (child == nullptr || child->visibility() == Visibility::Hidden) {
            continue;
        }
        const Size measured = context.measure_child(*child, content_constraints);
        const LayoutProperties& properties = child->layout_properties();
        Item item;
        item.view = child.get();
        item.desired_main = main_extent(measured, axis_);
        item.desired_cross = cross_extent(measured, axis_);
        item.grow = properties.flex_grow;
        item.shrink = properties.flex_shrink;
        item.cross = properties.cross_alignment;
        item.baseline = properties.align_baseline && axis_ == Axis::Horizontal;
        grow_total += item.grow;
        shrink_total += item.shrink;
        desired_total += item.desired_main;
        if (item.baseline) {
            any_baseline = true;
            baseline_max = std::max(baseline_max, child->content_baseline());
        }
        items.push_back(item);
    }
    if (items.empty()) {
        return;
    }

    const float available_main =
        axis_ == Axis::Horizontal ? content.size.width : content.size.height;
    const std::size_t gaps = items.size() - 1;
    float gap = spacing_;
    float free = available_main - desired_total - gap * float(gaps);
    MainAxisAlignment alignment = layout_properties().main_alignment;
    if (free > 0.0F) {
        if (grow_total > 0.0F) {
            for (Item& item : items) {
                item.desired_main += free * item.grow / grow_total;
            }
            free = 0.0F;
            alignment = MainAxisAlignment::Start; // flex consumed it all
        } else if (alignment == MainAxisAlignment::SpaceBetween && gaps > 0) {
            gap += free / float(gaps);
            free = 0.0F;
        }
    } else if (free < 0.0F && shrink_total > 0.0F) {
        for (Item& item : items) {
            const float owed = -free * item.shrink / shrink_total;
            item.desired_main = std::max(0.0F, item.desired_main - owed);
        }
        free = 0.0F;
    }

    // Main-axis start cursor for the leftover placement policy.
    float cursor = 0.0F;
    if (free > 0.0F) {
        if (alignment == MainAxisAlignment::Center) {
            cursor = free * 0.5F;
        } else if (alignment == MainAxisAlignment::End) {
            cursor = free;
        }
    }
    // RTL flips the main axis: the semantic start is the trailing edge,
    // and a child's leading edge sits `size` before it.

    const float content_cross =
        axis_ == Axis::Horizontal ? content.size.height : content.size.width;
    for (const Item& item : items) {
        const float main_at = rtl
                                  ? available_main - cursor - item.desired_main
                                  : cursor;
        // Cross placement of the child's box.
        float cross_size = item.desired_cross;
        if (item.cross == CrossAxisAlignment::Stretch) {
            cross_size = content_cross;
        }
        float cross_offset = 0.0F;
        if (item.cross == CrossAxisAlignment::Center) {
            cross_offset = (content_cross - cross_size) * 0.5F;
        } else if (item.cross == CrossAxisAlignment::End) {
            cross_offset = content_cross - cross_size;
        }
        if (item.baseline && any_baseline) {
            cross_offset += baseline_max - item.view->content_baseline();
        }
        Rect assigned;
        if (axis_ == Axis::Horizontal) {
            assigned = Rect{Point{content.origin.x + main_at,
                                   content.origin.y + cross_offset},
                             Size{item.desired_main, cross_size}};
        } else {
            assigned = Rect{Point{content.origin.x + cross_offset,
                                   content.origin.y + main_at},
                             Size{cross_size, item.desired_main}};
        }
        context.arrange_child(*item.view, assigned);
        cursor += item.desired_main + gap;
    }
}

void Stack::paint(Painter& painter, const PaintContext& context) const {
    // Clipped overflow: the content paints inside this clip scope; the
    // children draw after the scope's push in tree order.
    (void)painter.clip(context.bounds());
}

} // namespace fluido
