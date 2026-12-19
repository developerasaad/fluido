// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/graphics/path.hpp>

#include <algorithm>
#include <cmath>

namespace fluido {

namespace {

bool point_is_finite(const Point& point) noexcept {
    return point.is_finite();
}

} // namespace

Path& Path::move_to(const Point& point) {
    append(Verb::Move, {point, point});
    return *this;
}

Path& Path::line_to(const Point& point) {
    append(Verb::Line, {point, point});
    return *this;
}

Path& Path::quadratic_to(const Point& control, const Point& end) {
    append(Verb::Quadratic, {control, end, end});
    return *this;
}

Path& Path::cubic_to(const Point& control_a, const Point& control_b,
                      const Point& end) {
    append(Verb::Cubic, {control_a, control_b, end});
    return *this;
}

Path& Path::close() {
    append(Verb::Close, {});
    return *this;
}

void Path::append(Verb verb, std::initializer_list<Point> points) {
    Segment segment;
    segment.verb = verb;
    std::size_t count = 0;
    for (const Point& point : points) {
        if (count < 3) {
            segment.points[count] = point;
        }
        ++count;
    }
    segment.point_count = static_cast<std::uint8_t>(verb == Verb::Move ? 1
                                      : verb == Verb::Line ? 1
                                      : verb == Verb::Quadratic ? 2
                                      : verb == Verb::Cubic ? 3
                                      : 0);
    segments_.push_back(segment);
}

bool Path::is_valid() const noexcept {
    for (const Segment& segment : segments_) {
        for (std::uint8_t i = 0; i < segment.point_count; ++i) {
            if (!point_is_finite(segment.points[i])) {
                return false;
            }
        }
    }
    return true;
}

Rect Path::bounds() const noexcept {
    // Conservative bounds: the box of every recorded point including curve
    // control points. Degenerate single points yield a zero-extent rect at
    // that point; an empty path yields the default empty rect.
    bool any = false;
    float x0 = 0.0F;
    float y0 = 0.0F;
    float x1 = 0.0F;
    float y1 = 0.0F;
    for (const Segment& segment : segments_) {
        for (std::uint8_t i = 0; i < segment.point_count; ++i) {
            const Point& point = segment.points[i];
            if (!point_is_finite(point)) {
                continue;
            }
            if (!any) {
                any = true;
                x0 = x1 = point.x;
                y0 = y1 = point.y;
            } else {
                x0 = std::min(x0, point.x);
                y0 = std::min(y0, point.y);
                x1 = std::max(x1, point.x);
                y1 = std::max(y1, point.y);
            }
        }
    }
    if (!any) {
        return Rect{};
    }
    return Rect{Point{x0, y0}, Size{x1 - x0, y1 - y0}};
}

} // namespace fluido
