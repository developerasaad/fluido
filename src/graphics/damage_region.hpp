// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private graphics domain header: the damage region of one render in target
// pixel space. Bounded by a cap on tracked rectangles; exceeding the cap
// or an unprovable region degrades to a full-target rectangle, which is
// always correct and simply costs a full repaint.

#include <cstdint>
#include <vector>

#include <fluido/foundation/geometry.hpp>

// Export control for the designated test seam (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

class DamageRegion {
public:
    // Maximum number of rectangles tracked before degrading to full.
    static constexpr std::size_t kMaxRects = 16;

    DamageRegion() = default;

    void add_rect(const Rect& rect) {
        if (rect.is_empty() || full_) {
            return;
        }
        rects_.push_back(rect);
        if (rects_.size() > kMaxRects) {
            mark_full();
        }
    }

    void mark_full() {
        full_ = true;
        rects_.clear();
    }

    bool is_empty() const noexcept { return !full_ && rects_.empty(); }
    bool is_full() const noexcept { return full_; }

    // Rectangles clamped into the given extent; a full region is the whole
    // extent. Pixel coordinates are integers stored in float components.
    FLUIDO_API std::vector<Rect> clamped_rects(const PixelSize& extent) const;
    FLUIDO_API Rect bounding_rect(const PixelSize& extent) const;

    // Exact area of the union of the clamped rectangles, or the full extent
    // area. Computed by a horizontal sweep over the interval set.
    FLUIDO_API std::uint64_t pixel_count(const PixelSize& extent) const;

    const std::vector<Rect>& rects() const noexcept { return rects_; }

private:
    std::vector<Rect> rects_;
    bool full_ = false;
};

} // namespace fluido
