// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "path_geometry.hpp"

#include <cmath>
#include <limits>

namespace fluido {

namespace {

constexpr float kPi = 3.14159265358979323846F;

Point lerp(const Point& a, const Point& b, float t) noexcept {
    return Point{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

void flatten_quadratic(const Point& p0, const Point& c, const Point& p1,
                       float tolerance, std::vector<Point>& out,
                       std::size_t depth) {
    // Flatness: the control point's distance to the chord bounds the chordal
    // error of the emitted segments.
    const float chord_x = p1.x - p0.x;
    const float chord_y = p1.y - p0.y;
    const float chord2 = chord_x * chord_x + chord_y * chord_y;
    const bool flat =
        chord2 <= std::numeric_limits<float>::min() ||
        std::fabs((c.x - p0.x) * chord_y - (c.y - p0.y) * chord_x) /
                std::sqrt(chord2) <=
            tolerance;
    if (depth > 16 || flat) {
        out.push_back(p1);
        return;
    }
    const Point c0 = lerp(p0, c, 0.5F);
    const Point c1 = lerp(c, p1, 0.5F);
    const Point mid = lerp(c0, c1, 0.5F);
    flatten_quadratic(p0, c0, mid, tolerance, out, depth + 1);
    flatten_quadratic(mid, c1, p1, tolerance, out, depth + 1);
}

void flatten_cubic(const Point& p0, const Point& c1, const Point& c2,
                   const Point& p1, float tolerance, std::vector<Point>& out,
                   std::size_t depth) {
    const float chord_x = p1.x - p0.x;
    const float chord_y = p1.y - p0.y;
    const float chord = std::sqrt(chord_x * chord_x + chord_y * chord_y);
    const bool flat =
        chord <= std::numeric_limits<float>::min() ||
        (std::fabs((c1.x - p0.x) * chord_y - (c1.y - p0.y) * chord_x) +
         std::fabs((c2.x - p0.x) * chord_y - (c2.y - p0.y) * chord_x)) /
                chord <=
            tolerance;
    if (depth > 16 || flat) {
        out.push_back(p1);
        return;
    }
    const Point a = lerp(p0, c1, 0.5F);
    const Point b = lerp(c1, c2, 0.5F);
    const Point c = lerp(c2, p1, 0.5F);
    const Point d = lerp(a, b, 0.5F);
    const Point e = lerp(b, c, 0.5F);
    const Point mid = lerp(d, e, 0.5F);
    flatten_cubic(p0, a, d, mid, tolerance, out, depth + 1);
    flatten_cubic(mid, e, c, p1, tolerance, out, depth + 1);
}

struct Polyline {
    std::vector<Point> points;
    bool closed = false;
};

// Converts recorded segments to polylines; curve flattening uses the given
// chordal tolerance. Close() records the closing point; open subpaths end
// where their last point stands.
std::vector<Polyline> path_polylines(const Path& path, float tolerance) {
    std::vector<Polyline> lines;
    Point current{};
    Polyline* active = nullptr;
    for (const Path::Segment& segment : path.segments()) {
        switch (segment.verb) {
        case Path::Verb::Move: {
            Polyline line;
            line.points.push_back(segment.points[0]);
            lines.push_back(line);
            active = &lines.back();
            current = segment.points[0];
            break;
        }
        case Path::Verb::Line: {
            if (active == nullptr) {
                break;
            }
            active->points.push_back(segment.points[0]);
            current = segment.points[0];
            break;
        }
        case Path::Verb::Quadratic: {
            if (active == nullptr) {
                break;
            }
            flatten_quadratic(current, segment.points[0], segment.points[1],
                              tolerance, active->points, 0);
            current = segment.points[1];
            break;
        }
        case Path::Verb::Cubic: {
            if (active == nullptr) {
                break;
            }
            flatten_cubic(current, segment.points[0], segment.points[1],
                          segment.points[2], tolerance, active->points, 0);
            current = segment.points[2];
            break;
        }
        case Path::Verb::Close: {
            if (active != nullptr && !active->points.empty()) {
                if (active->points.front() != active->points.back()) {
                    active->points.push_back(active->points.front());
                }
                active->closed = true;
            }
            active = nullptr;
            break;
        }
        }
    }
    return lines;
}

Point unit_or_default(const Point& vector, const Point& fallback) noexcept {
    const float length = std::sqrt(vector.x * vector.x + vector.y * vector.y);
    if (length <= std::numeric_limits<float>::min()) {
        return fallback;
    }
    return Point{vector.x / length, vector.y / length};
}

// Intersection of the infinite lines through a along dir_a and b along
// dir_b; false when (nearly) parallel.
bool line_intersect(const Point& a, const Point& dir_a, const Point& b,
                    const Point& dir_b, Point& out) noexcept {
    const float denominator = dir_a.x * dir_b.y - dir_a.y * dir_b.x;
    if (std::fabs(denominator) < 1e-12F) {
        return false;
    }
    const float t = ((b.x - a.x) * dir_b.y - (b.y - a.y) * dir_b.x) /
                    denominator;
    out = Point{a.x + dir_a.x * t, a.y + dir_a.y * t};
    return true;
}

// Points on the circle of radius around center from a to b through the side
// that contains `through`; both endpoints included.
std::vector<Point> arc_points(const Point& center, float radius,
                              const Point& a, const Point& b,
                              const Point& through) {
    auto angle_of = [&](const Point& p) {
        return std::atan2(p.y - center.y, p.x - center.x);
    };
    const auto normalize = [](float angle) {
        return std::fmod(angle + 3.0F * kPi, 2.0F * kPi) - kPi;
    };
    const float delta = normalize(angle_of(b) - angle_of(a));
    const float through_delta =
        normalize(angle_of(through) - angle_of(a));
    const bool through_on_short_arc =
        delta * through_delta > 0.0F &&
        std::fabs(through_delta) <= std::fabs(delta);
    const float sweep = through_on_short_arc
                            ? delta
                            : delta - std::copysign(2.0F * kPi, delta);
    // Segment step for a 0.25-unit chord error at this radius.
    const float step = radius > 0.5F
                           ? 2.0F * std::acos(std::max(
                                        -1.0F, 1.0F - 0.25F / radius))
                           : 0.5F;
    const int count = std::max(
        2, static_cast<int>(std::ceil(std::fabs(sweep) / std::max(step, 0.05F))));
    const float start = angle_of(a);
    std::vector<Point> points;
    for (int i = 0; i <= count; ++i) {
        const float angle = start + sweep * float(i) / float(count);
        points.push_back(Point{center.x + radius * std::cos(angle),
                               center.y + radius * std::sin(angle)});
    }
    return points;
}

// Side geometry at one vertex of a stroked subpath.
struct SideVertex {
    // Emitted boundary points of the side at the vertex.
    std::vector<Point> points;
    // Intersection of the two offset lines at an interior non-collinear
    // vertex, with its distance from the vertex.
    Point intersection{};
    float miter_distance = 0.0F;
    bool has_intersection = false;
};

} // namespace

std::vector<Polygon> flatten_path(const Path& path, float tolerance) {
    std::vector<Polygon> polygons;
    for (const Polyline& line : path_polylines(path, tolerance)) {
        if (line.points.size() >= 3) {
            polygons.push_back(line.points);
        }
    }
    return polygons;
}

std::vector<Polygon> stroke_outline(const Path& path,
                                    const StrokeStyle& style,
                                    float tolerance) {
    const std::vector<Polyline> lines = path_polylines(path, tolerance);
    const float radius = style.width * 0.5F;
    std::vector<Polygon> outlines;
    for (const Polyline& line : lines) {
        if (line.points.size() < 2 || radius <= 0.0F) {
            continue;
        }
        const std::size_t n = line.points.size();
        const std::size_t segment_count = n - 1;
        std::vector<Point> dirs(segment_count);
        std::vector<Point> normals(segment_count); // +side normal of each segment
        for (std::size_t i = 0; i < segment_count; ++i) {
            const Point raw{line.points[i + 1].x - line.points[i].x,
                            line.points[i + 1].y - line.points[i].y};
            dirs[i] = unit_or_default(raw, Point{1.0F, 0.0F});
            normals[i] = Point{dirs[i].y, -dirs[i].x};
        }

        // Boundary points of one offset side at every vertex.
        const auto side_vertices = [&](float sign) {
            std::vector<SideVertex> vertices(n);
            for (std::size_t i = 0; i < n; ++i) {
                const Point& v = line.points[i];
                if (i > 0 && i + 1 < n) {
                    const Point& n0 = normals[i - 1];
                    const Point& n1 = normals[i];
                    const Point o0{v.x + sign * radius * n0.x,
                                   v.y + sign * radius * n0.y};
                    const Point o1{v.x + sign * radius * n1.x,
                                   v.y + sign * radius * n1.y};
                    Point cross{};
                    if (!line_intersect(o0, dirs[i - 1], o1, dirs[i],
                                        cross)) {
                        // Collinear continuation: one offset point.
                        vertices[i].points.push_back(o0);
                        continue;
                    }
                    vertices[i].points = {o0, o1};
                    vertices[i].intersection = cross;
                    vertices[i].miter_distance =
                        std::sqrt((cross.x - v.x) * (cross.x - v.x) +
                                  (cross.y - v.y) * (cross.y - v.y));
                    vertices[i].has_intersection = true;
                } else {
                    const Point& nrm = normals[i + 1 < n ? i : i - 1];
                    vertices[i].points.push_back(Point{
                        v.x + sign * radius * nrm.x,
                        v.y + sign * radius * nrm.y});
                }
            }
            return vertices;
        };

        struct MutableSideVertex {
            std::vector<Point> points;
            Point o0{};
            Point o1{};
            Point intersection{};
            bool has_intersection = false;
            float miter_distance = 0.0F;
        };
        std::vector<MutableSideVertex> plus(n);
        std::vector<MutableSideVertex> minus(n);
        {
            const std::vector<SideVertex> plus_built = side_vertices(+1.0F);
            const std::vector<SideVertex> minus_built = side_vertices(-1.0F);
            for (std::size_t i = 0; i < n; ++i) {
                plus[i].points = plus_built[i].points;
                if (plus_built[i].has_intersection) {
                    plus[i].o0 = plus_built[i].points[0];
                    plus[i].o1 = plus_built[i].points[1];
                    plus[i].intersection = plus_built[i].intersection;
                    plus[i].has_intersection = true;
                    plus[i].miter_distance = plus_built[i].miter_distance;
                }
                minus[i].points = minus_built[i].points;
                if (minus_built[i].has_intersection) {
                    minus[i].o0 = minus_built[i].points[0];
                    minus[i].o1 = minus_built[i].points[1];
                    minus[i].intersection = minus_built[i].intersection;
                    minus[i].has_intersection = true;
                    minus[i].miter_distance = minus_built[i].miter_distance;
                }
            }
        }

        // Join resolution at interior vertices: the turn direction picks
        // the outer side deterministically (the cross product of the
        // adjacent directions; the distance heuristic is ambiguous at
        // right angles). The outer side carries the join style; the inner
        // side keeps the intersection point that trims the inside corner.
        for (std::size_t i = 1; i + 1 < n; ++i) {
            if (!plus[i].has_intersection || !minus[i].has_intersection) {
                continue;
            }
            const Point& v = line.points[i];
            const float cross = dirs[i - 1].x * dirs[i].y -
                                 dirs[i - 1].y * dirs[i].x;
            const bool plus_outer = cross > 0.0F;
            MutableSideVertex& outer = plus_outer ? plus[i] : minus[i];
            MutableSideVertex& inner = plus_outer ? minus[i] : plus[i];
            inner.points = {inner.intersection};
            if (style.join == StrokeJoin::Round) {
                outer.points = arc_points(v, radius, outer.o0, outer.o1,
                                          outer.intersection);
            } else if (style.join == StrokeJoin::Bevel) {
                outer.points = {outer.o0, outer.o1};
            } else if (outer.miter_distance / style.width <=
                       style.miter_limit) {
                outer.points = {outer.intersection};
            } else {
                outer.points = {outer.o0, outer.o1};
            }
        }

        Polygon outline;
        for (std::size_t i = 0; i < n; ++i) {
            for (const Point& point : plus[i].points) {
                outline.push_back(point);
            }
        }
        // End cap from the +side end to the -side end.
        const Point& end = line.points[n - 1];
        const Point end_normal = normals[segment_count - 1];
        const Point end_plus{end.x + radius * end_normal.x,
                             end.y + radius * end_normal.y};
        const Point end_minus{end.x - radius * end_normal.x,
                              end.y - radius * end_normal.y};
        if (!line.closed) {
            if (style.cap == StrokeCap::Butt) {
                outline.push_back(end_minus);
            } else if (style.cap == StrokeCap::Round) {
                for (const Point& point :
                     arc_points(end, radius, end_plus, end_minus,
                                Point{end.x + radius * dirs[segment_count - 1].x,
                                      end.y +
                                          radius * dirs[segment_count - 1].y})) {
                    outline.push_back(point);
                }
            } else {
                const Point& d = dirs[segment_count - 1];
                outline.push_back(Point{end.x + radius * d.x +
                                            radius * end_normal.x,
                                        end.y + radius * d.y +
                                            radius * end_normal.y});
                outline.push_back(Point{end.x + radius * d.x -
                                            radius * end_normal.x,
                                        end.y + radius * d.y -
                                            radius * end_normal.y});
            }
        }
        for (std::size_t i = n; i-- > 0;) {
            for (const Point& point : minus[i].points) {
                outline.push_back(point);
            }
        }
        // Start cap from the -side start to the +side start.
        const Point& start = line.points[0];
        const Point start_normal = normals[0];
        const Point start_minus{start.x - radius * start_normal.x,
                                 start.y - radius * start_normal.y};
        const Point start_plus{start.x + radius * start_normal.x,
                               start.y + radius * start_normal.y};
        if (!line.closed) {
            if (style.cap == StrokeCap::Butt) {
                outline.push_back(start_plus);
            } else if (style.cap == StrokeCap::Round) {
                for (const Point& point :
                     arc_points(start, radius, start_minus, start_plus,
                                Point{start.x - radius * dirs[0].x,
                                      start.y - radius * dirs[0].y})) {
                    outline.push_back(point);
                }
            } else {
                const Point& d = dirs[0];
                outline.push_back(Point{start.x - radius * d.x -
                                            radius * start_normal.x,
                                        start.y - radius * d.y -
                                            radius * start_normal.y});
                outline.push_back(Point{start.x - radius * d.x +
                                            radius * start_normal.x,
                                        start.y - radius * d.y +
                                            radius * start_normal.y});
            }
        }
        if (outline.size() >= 3) {
            outlines.push_back(std::move(outline));
        }
    }
    return outlines;
}

} // namespace fluido
