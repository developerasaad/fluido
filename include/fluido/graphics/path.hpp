// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <vector>

#include <fluido/foundation/geometry.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Rule used when a path's subpaths overlap or nest: Winding fills every
// point with a nonzero accumulated winding number (holes require an
// opposite subpath direction); EvenOdd fills points with an odd crossing
// count (holes require any reverse enclosure, regardless of direction).
enum class FillRule {
    Winding,
    EvenOdd,
};

// An immutable recorded vector path in logical units. A path is built
// subpath by subpath: move_to starts one, close() ends the current one, and
// an implicit close is applied to any open subpath when the path is used.
// All curve inputs must be finite; is_valid() reports the recorded state.
class Path {
public:
    enum class Verb {
        Move,
        Line,
        Quadratic,
        Cubic,
        Close,
    };

    // One recorded verb plus the points it consumes (unconsumed entries of
    // points are zero). Segments are value-comparable, which supports the
    // display-list equality the scene damage diff relies on.
    struct Segment {
        Verb verb = Verb::Move;
        std::uint8_t point_count = 0;
        Point points[3]{};

        friend bool operator==(const Segment& a, const Segment& b) noexcept {
            if (a.verb != b.verb || a.point_count != b.point_count) {
                return false;
            }
            for (std::uint8_t i = 0; i < a.point_count; ++i) {
                if (a.points[i] != b.points[i]) {
                    return false;
                }
            }
            return true;
        }
        friend bool operator!=(const Segment& a, const Segment& b) noexcept {
            return !(a == b);
        }
    };

    Path() = default;

    FLUIDO_API Path& move_to(const Point& point);
    FLUIDO_API Path& line_to(const Point& point);
    FLUIDO_API Path& quadratic_to(const Point& control, const Point& end);
    FLUIDO_API Path& cubic_to(const Point& control_a, const Point& control_b,
                              const Point& end);
    FLUIDO_API Path& close();

    void set_fill_rule(FillRule rule) noexcept { fill_rule_ = rule; }
    FillRule fill_rule() const noexcept { return fill_rule_; }

    // A path with no segments draws nothing. A path is usable when every
    // recorded point is finite; non-finite input records the path invalid
    // and a recording that draws it fails to finish.
    bool is_empty() const noexcept { return segments_.empty(); }
    FLUIDO_API bool is_valid() const noexcept;

    // Conservative bounds of the recorded geometry: the bounding box of all
    // segment points including curve control points, so no drawn coverage
    // lies outside it. An empty path has an empty bounds.
    FLUIDO_API Rect bounds() const noexcept;

    const std::vector<Segment>& segments() const noexcept { return segments_; }

    friend bool operator==(const Path& a, const Path& b) noexcept {
        return a.fill_rule_ == b.fill_rule_ && a.segments_ == b.segments_;
    }
    friend bool operator!=(const Path& a, const Path& b) noexcept {
        return !(a == b);
    }

private:
    void append(Verb verb, std::initializer_list<Point> points);

    std::vector<Segment> segments_;
    FillRule fill_rule_ = FillRule::Winding;
};

// Style of a stroked path outline. Joins and caps follow the recorded
// direction of each subpath. miter_limit is the maximum ratio of miter
// length to the stroke width; a sharper join is beveled instead of spiked.
enum class StrokeCap {
    Butt,
    Round,
    Square,
};

enum class StrokeJoin {
    Miter,
    Round,
    Bevel,
};

struct StrokeStyle {
    float width = 1.0F;
    StrokeCap cap = StrokeCap::Butt;
    StrokeJoin join = StrokeJoin::Miter;
    float miter_limit = 10.0F;

    constexpr bool is_valid() const noexcept;

    friend constexpr bool operator==(const StrokeStyle& a,
                                     const StrokeStyle& b) noexcept {
        return a.width == b.width && a.cap == b.cap && a.join == b.join &&
               a.miter_limit == b.miter_limit;
    }
    friend constexpr bool operator!=(const StrokeStyle& a,
                                      const StrokeStyle& b) noexcept {
        return !(a == b);
    }
};

constexpr bool StrokeStyle::is_valid() const noexcept {
    return width > 0.0F && miter_limit >= 1.0F &&
           (cap == StrokeCap::Butt || cap == StrokeCap::Round ||
            cap == StrokeCap::Square) &&
           (join == StrokeJoin::Miter || join == StrokeJoin::Round ||
            join == StrokeJoin::Bevel);
}

} // namespace fluido
