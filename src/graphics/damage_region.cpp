// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "damage_region.hpp"

#include <algorithm>
#include <cmath>

namespace fluido {

namespace {

Rect clamp_to_extent(const Rect& rect, const PixelSize& extent) {
    const Rect target_rect{
        Point{0.0F, 0.0F},
        Size{float(extent.width), float(extent.height)}};
    return rect.intersection(target_rect);
}

} // namespace

std::vector<Rect> DamageRegion::clamped_rects(const PixelSize& extent) const {
    if (full_) {
        return {Rect{Point{}, Size{float(extent.width), float(extent.height)}}};
    }
    std::vector<Rect> clamped;
    clamped.reserve(rects_.size());
    for (const Rect& rect : rects_) {
        const Rect clipped = clamp_to_extent(rect, extent);
        if (!clipped.is_empty()) {
            clamped.push_back(clipped);
        }
    }
    return clamped;
}

Rect DamageRegion::bounding_rect(const PixelSize& extent) const {
    if (full_) {
        return Rect{Point{}, Size{float(extent.width), float(extent.height)}};
    }
    Rect bounds{};
    for (const Rect& rect : clamped_rects(extent)) {
        bounds = bounds.unite(rect);
    }
    return bounds;
}

std::uint64_t DamageRegion::pixel_count(const PixelSize& extent) const {
    if (full_) {
        return extent.pixels();
    }
    // Exact union area by horizontal sweep: events at every rectangle
    // x edge, with the covered y-interval length between each pair of
    // consecutive x events accumulated.
    struct Side {
        float x = 0.0F;
        float y0 = 0.0F;
        float y1 = 0.0F;
        bool opens = false;
    };
    std::vector<Side> sides;
    sides.reserve(rects_.size() * 2);
    for (const Rect& rect : clamped_rects(extent)) {
        sides.push_back(Side{rect.left(), rect.top(), rect.bottom(), true});
        sides.push_back(Side{rect.right(), rect.top(), rect.bottom(), false});
    }
    std::sort(sides.begin(), sides.end(), [](const Side& a, const Side& b) {
        return a.x != b.x ? a.x < b.x : a.opens == false;
    });
    std::uint64_t area = 0;
    std::vector<std::pair<float, float>> spans;
    for (std::size_t i = 0; i < sides.size(); ++i) {
        if (i > 0 && !spans.empty()) {
            const float dx = sides[i].x - sides[i - 1].x;
            if (dx > 0.0F) {
                // Covered length of the union of the active y spans;
                // overlapping rectangles must not double-count.
                std::sort(spans.begin(), spans.end());
                float covered = 0.0F;
                float span_end = spans.front().first;
                for (const auto& span : spans) {
                    if (span.second > span_end) {
                        covered += span.second - std::max(span.first, span_end);
                        span_end = span.second;
                    }
                }
                area += std::uint64_t(dx * covered);
            }
        }
        // Open or close this rectangle's y span in the active set.
        if (sides[i].opens) {
            spans.emplace_back(sides[i].y0, sides[i].y1);
        } else {
            for (auto it = spans.begin(); it != spans.end(); ++it) {
                if (it->first == sides[i].y0 && it->second == sides[i].y1) {
                    spans.erase(it);
                    break;
                }
            }
        }
    }
    return area;
}

} // namespace fluido
