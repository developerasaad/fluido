#include <fluido/icon.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace fluido {
namespace {

// --- Path representation ---------------------------------------------------

struct Point {
    float x, y;
};

struct Curve {
    // Cubic Bezier in the 24 by 24 grid.
    Point p0, p1, p2, p3;
};

enum class Cmd : unsigned char { Move, Line, Curve, Arc, Close };

struct PathPart {
    bool stroke;  // false: nonzero fill, true: round stroke of width 1.9
    // Flattened polygon in 24x24 space, built at raster time.
    std::vector<Point> input;
    std::vector<unsigned char> cmds;
    std::vector<float> args;
};

// SVG path parser for the subset the icon set uses: M/L/C/A/Z with implicit
// argument repetition. Arcs are stored as endpoint parameterization.
struct Parser {
    const char* p;
    char last_cmd = 0;
    Point cur{0, 0};
    Point start{0, 0};

    explicit Parser(const char* s) : p(s) {}

    void skip() {
        while (*p == ' ' || *p == ',') ++p;
    }
    float number() {
        skip();
        char* end = nullptr;
        const float v = std::strtof(p, &end);
        p = end;
        return v;
    }

    void run(PathPart& part) {
        while (true) {
            skip();
            if (*p == '\0') break;
            char c = *p++;
            switch (c) {
                case 'M':
                case 'm':
                case 'L':
                case 'l':
                case 'C':
                case 'c':
                case 'A':
                case 'a':
                case 'Z':
                case 'z':
                    last_cmd = c;
                    break;
                default:
                    continue;  // spaces or separators
            }
            if (last_cmd == 'Z' || last_cmd == 'z') {
                part.cmds.push_back(static_cast<unsigned char>(Cmd::Close));
                continue;
            }
            // First argument group after the command letter, then repeated
            // groups of the same arity until the next letter.
            const int arity = (last_cmd == 'C' || last_cmd == 'c') ? 6 : ((last_cmd == 'A' || last_cmd == 'a') ? 7 : 2);
            while (true) {
                skip();
                if (*p == '\0' || (*p >= 'A' && *p <= 'z' && *p != 'e' && *p != 'E')) break;
                float a[7];
                for (int i = 0; i < arity; ++i) a[i] = number();
                apply(part, last_cmd, a);
            }
        }
    }

    void apply(PathPart& part, char cmd, const float* a) {
        const bool rel = cmd >= 'a';
        Point to;
        switch (cmd | 0x20) {
            case 'm':
                to = Point{a[0], a[1]};
                if (rel) {
                    to.x += cur.x;
                    to.y += cur.y;
                }
                part.cmds.push_back(static_cast<unsigned char>(Cmd::Move));
                part.args.push_back(to.x);
                part.args.push_back(to.y);
                cur = to;
                start = to;
                break;
            case 'l': {
                to = Point{a[0], a[1]};
                if (rel) {
                    to.x += cur.x;
                    to.y += cur.y;
                }
                part.cmds.push_back(static_cast<unsigned char>(Cmd::Line));
                part.args.push_back(to.x);
                part.args.push_back(to.y);
                cur = to;
                break;
            }
            case 'c': {
                Point c1{a[0], a[1]}, c2{a[2], a[3]}, end{a[4], a[5]};
                if (rel) {
                    c1.x += cur.x; c1.y += cur.y;
                    c2.x += cur.x; c2.y += cur.y;
                    end.x += cur.x; end.y += cur.y;
                }
                part.cmds.push_back(static_cast<unsigned char>(Cmd::Curve));
                part.args.push_back(c1.x);
                part.args.push_back(c1.y);
                part.args.push_back(c2.x);
                part.args.push_back(c2.y);
                part.args.push_back(end.x);
                part.args.push_back(end.y);
                cur = end;
                break;
            }
            case 'a': {
                Point end{a[5], a[6]};
                if (rel) {
                    end.x += cur.x;
                    end.y += cur.y;
                }
                part.cmds.push_back(static_cast<unsigned char>(Cmd::Arc));
                part.args.push_back(a[0]);  // rx
                part.args.push_back(a[1]);  // ry
                part.args.push_back(a[2]);  // rotation
                part.args.push_back(a[3]);  // large arc
                part.args.push_back(a[4]);  // sweep
                part.args.push_back(end.x);
                part.args.push_back(end.y);
                cur = end;
                break;
            }
            default:
                break;
        }
    }
};

// --- Geometry: flattening ---------------------------------------------------

std::vector<Point> flatten(const PathPart& part, float scale) {
    // Curves are flattened so the sagitta stays well under a tenth of a
    // pixel at the target scale.
    std::vector<Point> out;
    Point cur{0, 0};
    std::size_t ai = 0;
    for (unsigned char c : part.cmds) {
        switch (static_cast<Cmd>(c)) {
            case Cmd::Move: {
                const Point to{part.args[ai] * scale, part.args[ai + 1] * scale};
                ai += 2;
                if (!out.empty()) out.push_back(Point{NAN, NAN});  // subpath break
                out.push_back(to);
                cur = to;
                break;
            }
            case Cmd::Line: {
                const Point to{part.args[ai] * scale, part.args[ai + 1] * scale};
                ai += 2;
                out.push_back(to);
                cur = to;
                break;
            }
            case Cmd::Curve: {
                const Point c1{part.args[ai] * scale, part.args[ai + 1] * scale};
                const Point c2{part.args[ai + 2] * scale, part.args[ai + 3] * scale};
                const Point to{part.args[ai + 4] * scale, part.args[ai + 5] * scale};
                ai += 6;
                const float len = std::hypot(c1.x - cur.x, c1.y - cur.y)
                                + std::hypot(c2.x - c1.x, c2.y - c1.y)
                                + std::hypot(to.x - c2.x, to.y - c2.y);
                const int n = std::max(1, static_cast<int>(std::ceil(len / 0.25f)));
                for (int i = 1; i <= n; ++i) {
                    const float t = static_cast<float>(i) / n;
                    const float u = 1.0f - t;
                    out.push_back(Point{
                        u * u * u * cur.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x + t * t * t * to.x,
                        u * u * u * cur.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y + t * t * t * to.y});
                }
                cur = to;
                break;
            }
            case Cmd::Arc: {
                const float rx = part.args[ai] * scale;
                const float ry = part.args[ai + 1] * scale;
                const float rot = part.args[ai + 2];
                const bool large = part.args[ai + 3] != 0.0f;
                const bool sweep = part.args[ai + 4] != 0.0f;
                const Point to{part.args[ai + 5] * scale, part.args[ai + 6] * scale};
                ai += 7;
                // Endpoint to center parameterization (SVG appendix F).
                const float phi = rot * 3.141592653589793f / 180.0f;
                const float cosf_ = std::cos(phi);
                const float sinf_ = std::sin(phi);
                const float dx = (cur.x - to.x) / 2.0f;
                const float dy = (cur.y - to.y) / 2.0f;
                const float x1 = cosf_ * dx + sinf_ * dy;
                const float y1 = -sinf_ * dx + cosf_ * dy;
                float r_x = std::abs(rx);
                float r_y = std::abs(ry);
                float lam = (x1 * x1) / (r_x * r_x) + (y1 * y1) / (r_y * r_y);
                if (lam > 1.0f) {
                    const float s = std::sqrt(lam);
                    r_x *= s;
                    r_y *= s;
                }
                float num = r_x * r_x * r_y * r_y - r_x * r_x * y1 * y1 - r_y * r_y * x1 * x1;
                float den = r_x * r_x * y1 * y1 + r_y * r_y * x1 * x1;
                float co = den == 0.0f ? 0.0f : std::sqrt(std::max(num / den, 0.0f));
                if (large == sweep) co = -co;
                const float cx = co * (r_x * y1 / r_y);
                const float cy = -co * (r_y * x1 / r_x);
                const float ctr_x = cosf_ * cx - sinf_ * cy + (cur.x + to.x) / 2.0f;
                const float ctr_y = sinf_ * cx + cosf_ * cy + (cur.y + to.y) / 2.0f;
                const auto angle = [&](float vx, float vy) {
                    float a = std::atan2(vy, vx);
                    if (a < 0) a += 2 * 3.141592653589793f;
                    return a;
                };
                float th1 = angle((x1 - cx) / r_x, (y1 - cy) / r_y);
                float th2 = angle((-x1 - cx) / r_x, (-y1 - cy) / r_y);
                float dth = th2 - th1;
                if (!sweep && dth > 0) dth -= 2 * 3.141592653589793f;
                if (sweep && dth < 0) dth += 2 * 3.141592653589793f;
                const int n = std::max(
                    1, static_cast<int>(std::ceil(std::abs(dth) / std::sqrt(std::max(r_x * r_y, 1.0f)) * 8.0f / 0.25f)));
                for (int i = 1; i <= n; ++i) {
                    const float t = th1 + dth * i / n;
                    const float px = cosf_ * (r_x * std::cos(t)) - sinf_ * (r_y * std::sin(t)) + ctr_x;
                    const float py = sinf_ * (r_x * std::cos(t)) + cosf_ * (r_y * std::sin(t)) + ctr_y;
                    out.push_back(Point{px, py});
                }
                cur = to;
                break;
            }
            case Cmd::Close:
                out.push_back(Point{NAN, NAN});  // subpath break
                break;
        }
    }
    return out;
}

// --- Fill rasterization (nonzero, area accumulation) ------------------------

void fill_polygon(const std::vector<Point>& pts, std::vector<float>& cover, int w, int h) {
    // Nonzero fill through exact horizontal spans on 16 subsample rows:
    // coverage quantization is 1/32 of a pixel vertically, exact horizontally.
    constexpr int SUB = 16;
    struct EdgeSpan {
        float x;
        int dir;
    };
    std::vector<EdgeSpan> spans;
    std::vector<double> accum(cover.size(), 0.0);

    std::size_t i = 0;
    while (i < pts.size()) {
        if (std::isnan(pts[i].x)) {
            ++i;
            continue;
        }
        std::size_t j = i;
        while (j + 1 < pts.size() && !std::isnan(pts[j + 1].x)) ++j;
        const std::size_t count = j - i + 1;
        if (count >= 3) {
            for (int s = 0; s < SUB; ++s) {
                spans.clear();
                for (std::size_t k = 0; k < count; ++k) {
                    const Point& a = pts[i + k];
                    const Point& b = pts[i + (k + 1) % count];
                    if (a.y == b.y) continue;
                    const float ys = s / static_cast<float>(SUB);
                    // Sample y in pixel space: rows are h pixels tall.
                    for (int row = 0; row < h; ++row) {
                        const float sy = row + ys;
                        const bool hit = (a.y <= sy && b.y > sy) || (b.y <= sy && a.y > sy);
                        if (!hit) continue;
                        const float t = (sy - a.y) / (b.y - a.y);
                        const float x = a.x + (b.x - a.x) * t;
                        spans.push_back(EdgeSpan{x, a.y < b.y ? 1 : -1});
                    }
                }
            }
        }
        i = j + 1;
    }
    // (The loop above only collects; the real work is below, once per row.)
    spans.clear();

    // Rebuild per subrow, computing inside spans and adding coverage.
    i = 0;
    std::vector<std::pair<Point, Point>> edges;
    while (i < pts.size()) {
        if (std::isnan(pts[i].x)) {
            ++i;
            continue;
        }
        std::size_t j = i;
        while (j + 1 < pts.size() && !std::isnan(pts[j + 1].x)) ++j;
        const std::size_t count = j - i + 1;
        if (count >= 3) {
            for (std::size_t k = 0; k < count; ++k) {
                edges.emplace_back(pts[i + k], pts[i + (k + 1) % count]);
            }
        }
        i = j + 1;
    }

    for (int row = 0; row < h; ++row) {
        for (int s = 0; s < SUB; ++s) {
            const float sy = row + (s + 0.5f) / SUB;
            spans.clear();
            for (const auto& [a, b] : edges) {
                if (a.y == b.y) continue;
                const bool hit = (a.y <= sy && b.y > sy) || (b.y <= sy && a.y > sy);
                if (!hit) continue;
                const float t = (sy - a.y) / (b.y - a.y);
                spans.push_back(EdgeSpan{a.x + (b.x - a.x) * t, a.y < b.y ? 1 : -1});
            }
            if (spans.empty()) continue;
            std::sort(spans.begin(), spans.end(), [](const EdgeSpan& l, const EdgeSpan& r) {
                return l.x < r.x;
            });
            int winding = 0;
            float span_start = 0.0f;
            for (const EdgeSpan& sp : spans) {
                if (winding == 0) {
                    span_start = sp.x;
                }
                winding += sp.dir;
                if (winding == 0) {
                    // Inside span [span_start, sp.x].
                    const float lo = std::max(span_start, 0.0f);
                    const float hi = std::min(sp.x, static_cast<float>(w));
                    const int c0 = std::max(0, static_cast<int>(std::floor(lo)));
                    const int c1 = std::min(w, static_cast<int>(std::ceil(hi)));
                    for (int col = c0; col < c1; ++col) {
                        const float l = std::max(lo, static_cast<float>(col));
                        const float r = std::min(hi, static_cast<float>(col) + 1.0f);
                        if (r > l) {
                            accum[static_cast<std::size_t>(row) * w + col] += (r - l) / SUB;
                        }
                    }
                }
            }
        }
    }
    for (std::size_t k = 0; k < cover.size(); ++k) {
        cover[k] = std::max(cover[k], static_cast<float>(std::min(1.0, accum[k])));
    }
}

// --- Stroke rasterization (round caps and joins, union of sweeps) -----------

void stroke_polyline(
    const Point* pts,
    std::size_t n,
    float half,
    std::vector<float>& cover,
    int w,
    int h) {
    const auto clamp_cov = [&](int x, int y, float c) {
        if (x >= 0 && x < w && y >= 0 && y < h) {
            const std::size_t at = static_cast<std::size_t>(y) * w + x;
            cover[at] = std::max(cover[at], c);
        }
    };
    const auto circle = [&](float cx, float cy) {
        const int x0 = std::max(0, static_cast<int>(std::floor(cx - half - 1)));
        const int x1 = std::min(w - 1, static_cast<int>(std::ceil(cx + half + 1)));
        const int y0 = std::max(0, static_cast<int>(std::floor(cy - half - 1)));
        const int y1 = std::min(h - 1, static_cast<int>(std::ceil(cy + half + 1)));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const float dx = x + 0.5f - cx;
                const float dy = y + 0.5f - cy;
                const float d = std::sqrt(dx * dx + dy * dy);
                const float c = std::min(1.0f, std::max(0.0f, half + 0.5f - d));
                clamp_cov(x, y, c);
            }
        }
    };
    const auto quad = [&](const Point& a, const Point& b) {
        // Rectangle swept by a segment of radius `half`, plus the two end
        // circles, is the exact round-cap stroke of that segment.
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len < 1e-6f) {
            circle(a.x, a.y);
            return;
        }
        const float nx = -dy / len * half;
        const float ny = dx / len * half;
        const Point q[4] = {
            Point{a.x + nx, a.y + ny},
            Point{b.x + nx, b.y + ny},
            Point{b.x - nx, b.y - ny},
            Point{a.x - nx, a.y - ny},
        };
        // Rasterize the convex quad by 2x2 supersampling.
        const int x0 = std::max(0, static_cast<int>(std::floor(std::min({q[0].x, q[1].x, q[2].x, q[3].x}))));
        const int x1 = std::min(w - 1, static_cast<int>(std::ceil(std::max({q[0].x, q[1].x, q[2].x, q[3].x}))));
        const int y0 = std::max(0, static_cast<int>(std::floor(std::min({q[0].y, q[1].y, q[2].y, q[3].y}))));
        const int y1 = std::min(h - 1, static_cast<int>(std::ceil(std::max({q[0].y, q[1].y, q[2].y, q[3].y}))));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                int hit = 0;
                for (int sy = 0; sy < 2; ++sy) {
                    for (int sx = 0; sx < 2; ++sx) {
                        const float px = x + 0.25f + 0.5f * sx;
                        const float py = y + 0.25f + 0.5f * sy;
                        // Convexity test valid for either winding.
                        int pos = 0;
                        int neg = 0;
                        for (int e = 0; e < 4; ++e) {
                            const Point& p0 = q[e];
                            const Point& p1 = q[(e + 1) % 4];
                            const float cross =
                                (p1.x - p0.x) * (py - p0.y) - (p1.y - p0.y) * (px - p0.x);
                            if (cross > 0) ++pos;
                            if (cross < 0) ++neg;
                        }
                        if (pos == 0 || neg == 0) ++hit;
                    }
                }
                if (hit > 0) clamp_cov(x, y, hit / 4.0f);
            }
        }
        circle(a.x, a.y);
        circle(b.x, b.y);
    };
    for (std::size_t k = 0; k + 1 < n; ++k) {
        quad(pts[k], pts[k + 1]);
    }
    if (n == 1) {
        circle(pts[0].x, pts[0].y);
    }
}

struct IconDef {
    Icon icon;
    const char* name;
    // Parts: pairs of (stroke?, path). Fills first, then strokes, in the
    // order of the upstream icons! macro.
    const char* fills[4];
    const char* strokes[4];
};

// clang-format off
constexpr IconDef ICONS[] = {
    {Icon::Check, "Check",
     {}, {"M5 12.5 L10 17.5 L19.5 7", {}, {}, {}}},
    {Icon::Close, "Close",
     {}, {"M6 6 L18 18 M18 6 L6 18", {}, {}, {}}},
    {Icon::Plus, "Plus",
     {}, {"M12 5 L12 19 M5 12 L19 12", {}, {}, {}}},
    {Icon::Minus, "Minus",
     {}, {"M5 12 L19 12", {}, {}, {}}},
    {Icon::ChevronRight, "ChevronRight",
     {}, {"M9 5 L16 12 L9 19", {}, {}, {}}},
    {Icon::ChevronLeft, "ChevronLeft",
     {}, {"M15 5 L8 12 L15 19", {}, {}, {}}},
    {Icon::ChevronDown, "ChevronDown",
     {}, {"M5 9 L12 16 L19 9", {}, {}, {}}},
    {Icon::ChevronUp, "ChevronUp",
     {}, {"M5 15 L12 8 L19 15", {}, {}, {}}},
    {Icon::ChevronsUpDown, "ChevronsUpDown",
     {}, {"M8 9.5 L12 5.5 L16 9.5 M8 14.5 L12 18.5 L16 14.5", {}, {}, {}}},
    {Icon::Search, "Search",
     {}, {"M17 10.5 A6.5 6.5 0 1 1 4 10.5 A6.5 6.5 0 1 1 17 10.5 Z M15.3 15.3 L20 20", {}, {}, {}}},
    {Icon::Home, "Home",
     {"M11 3.4 L4.2 9.2 C3.5 9.8 3.2 10.5 3.2 11.4 L3.2 18.6 C3.2 20 4.1 20.9 5.5 20.9 L9 20.9 L9 15.6 C9 14.8 9.6 14.2 10.4 14.2 L13.6 14.2 C14.4 14.2 15 14.8 15 15.6 L15 20.9 L18.5 20.9 C19.9 20.9 20.8 20 20.8 18.6 L20.8 11.4 C20.8 10.5 20.5 9.8 19.8 9.2 L13 3.4 C12.4 2.9 11.6 2.9 11 3.4 Z", {}, {}, {}},
     {}},
    {Icon::Grid, "Grid",
     {"M5.5 3.5 L9 3.5 C10.2 3.5 11 4.3 11 5.5 L11 9 C11 10.2 10.2 11 9 11 L5.5 11 C4.3 11 3.5 10.2 3.5 9 L3.5 5.5 C3.5 4.3 4.3 3.5 5.5 3.5 Z",
      "M15 3.5 L18.5 3.5 C19.7 3.5 20.5 4.3 20.5 5.5 L20.5 9 C20.5 10.2 19.7 11 18.5 11 L15 11 C13.8 11 13 10.2 13 9 L13 5.5 C13 4.3 13.8 3.5 15 3.5 Z",
      "M5.5 13 L9 13 C10.2 13 11 13.8 11 15 L11 18.5 C11 19.7 10.2 20.5 9 20.5 L5.5 20.5 C4.3 20.5 3.5 19.7 3.5 18.5 L3.5 15 C3.5 13.8 4.3 13 5.5 13 Z",
      "M15 13 L18.5 13 C19.7 13 20.5 13.8 20.5 15 L20.5 18.5 C20.5 19.7 19.7 20.5 18.5 20.5 L15 20.5 C13.8 20.5 13 19.7 13 18.5 L13 15 C13 13.8 13.8 13 15 13 Z"},
     {}},
    {Icon::Play, "Play",
     {"M7 4.9 C7 3.8 8.1 3.1 9.1 3.7 L20 10.6 C21 11.2 21 12.8 20 13.4 L9.1 20.3 C8.1 20.9 7 20.2 7 19.1 Z", {}, {}, {}},
     {}},
    {Icon::Pause, "Pause",
     {"M7.2 4 L8.8 4 C9.6 4 10.2 4.6 10.2 5.4 L10.2 18.6 C10.2 19.4 9.6 20 8.8 20 L7.2 20 C6.4 20 5.8 19.4 5.8 18.6 L5.8 5.4 C5.8 4.6 6.4 4 7.2 4 Z",
      "M15.2 4 L16.8 4 C17.6 4 18.2 4.6 18.2 5.4 L18.2 18.6 C18.2 19.4 17.6 20 16.8 20 L15.2 20 C14.4 20 13.8 19.4 13.8 18.6 L13.8 5.4 C13.8 4.6 14.4 4 15.2 4 Z",
      {}, {}},
     {}},
    {Icon::Forward, "Forward",
     {"M2.5 6.2 C2.5 5.2 3.6 4.7 4.4 5.2 L11.6 10.9 C12.3 11.5 12.3 12.5 11.6 13.1 L4.4 18.8 C3.6 19.3 2.5 18.8 2.5 17.8 Z",
      "M12.5 6.2 C12.5 5.2 13.6 4.7 14.4 5.2 L21.6 10.9 C22.3 11.5 22.3 12.5 21.6 13.1 L14.4 18.8 C13.6 19.3 12.5 18.8 12.5 17.8 Z",
      {}, {}},
     {}},
    {Icon::Backward, "Backward",
     {"M21.5 6.2 C21.5 5.2 20.4 4.7 19.6 5.2 L12.4 10.9 C11.7 11.5 11.7 12.5 12.4 13.1 L19.6 18.8 C20.4 19.3 21.5 18.8 21.5 17.8 Z",
      "M11.5 6.2 C11.5 5.2 10.4 4.7 9.6 5.2 L2.4 10.9 C1.7 11.5 1.7 12.5 2.4 13.1 L9.6 18.8 C10.4 19.3 11.5 18.8 11.5 17.8 Z",
      {}, {}},
     {}},
    {Icon::Heart, "Heart",
     {"M12 20.6 C11.6 20.6 11.2 20.4 10.8 20.1 C6 16.4 2.6 13 2.6 8.9 C2.6 5.8 4.9 3.6 7.7 3.6 C9.5 3.6 11 4.5 12 6.1 C13 4.5 14.5 3.6 16.3 3.6 C19.1 3.6 21.4 5.8 21.4 8.9 C21.4 13 18 16.4 13.2 20.1 C12.8 20.4 12.4 20.6 12 20.6 Z", {}, {}, {}},
     {}},
    {Icon::Star, "Star",
     {"M11.1 3.2 C11.5 2.4 12.5 2.4 12.9 3.2 L15.1 7.8 L20.2 8.5 C21.1 8.6 21.4 9.7 20.8 10.3 L17.1 13.8 L18 18.9 C18.2 19.8 17.3 20.4 16.5 20 L12 17.6 L7.5 20 C6.7 20.4 5.8 19.8 6 18.9 L6.9 13.8 L3.2 10.3 C2.6 9.7 2.9 8.6 3.8 8.5 L8.9 7.8 Z", {}, {}, {}},
     {}},
    {Icon::Bell, "Bell",
     {},
     {"M6 10 C6 6.5 8.5 4 12 4 C15.5 4 18 6.5 18 10 C18 14 19.5 15.5 20 17 L4 17 C4.5 15.5 6 14 6 10 Z M10 20 C10.5 20.8 11.2 21.2 12 21.2 C12.8 21.2 13.5 20.8 14 20", {}, {}, {}}},
    {Icon::User, "User",
     {"M12 11.4 C14.4 11.4 16.2 9.5 16.2 7.1 C16.2 4.7 14.4 2.8 12 2.8 C9.6 2.8 7.8 4.7 7.8 7.1 C7.8 9.5 9.6 11.4 12 11.4 Z",
      "M12 13.2 C7.4 13.2 3.9 16 3.9 19 C3.9 20.4 4.8 21.2 6.2 21.2 L17.8 21.2 C19.2 21.2 20.1 20.4 20.1 19 C20.1 16 16.6 13.2 12 13.2 Z",
      {}, {}},
     {}},
    {Icon::Gear, "Gear",
     {},
     {"M15.2 12 A3.2 3.2 0 1 1 8.8 12 A3.2 3.2 0 1 1 15.2 12 Z M10.2 4.2 L10.6 2.8 L13.4 2.8 L13.8 4.2 L16 5.1 L17.3 4.4 L19.3 6.4 L18.6 7.7 L19.5 9.9 L21 10.3 L21 13.4 L19.5 13.8 L18.6 16 L19.3 17.3 L17.3 19.3 L16 18.6 L13.8 19.5 L13.4 21 L10.6 21 L10.2 19.5 L8 18.6 L6.7 19.3 L4.7 17.3 L5.4 16 L4.5 13.8 L3 13.4 L3 10.6 L4.5 10.2 L5.4 8 L4.7 6.7 L6.7 4.7 L8 5.4 Z", {}, {}, {}}},
    {Icon::Ellipsis, "Ellipsis",
     {"M7 12 A1.8 1.8 0 1 1 3.4 12 A1.8 1.8 0 1 1 7 12 Z",
      "M13.8 12 A1.8 1.8 0 1 1 10.2 12 A1.8 1.8 0 1 1 13.8 12 Z",
      "M20.6 12 A1.8 1.8 0 1 1 17 12 A1.8 1.8 0 1 1 20.6 12 Z",
      {}},
     {}},
    {Icon::Share, "Share",
     {},
     {"M12 15 L12 3.5 M8 7 L12 3 L16 7 M8.5 10 L7 10 C5.6 10 5 10.6 5 12 L5 18.5 C5 19.9 5.6 20.5 7 20.5 L17 20.5 C18.4 20.5 19 19.9 19 18.5 L19 12 C19 10.6 18.4 10 17 10 L15.5 10", {}, {}, {}}},
    {Icon::Copy, "Copy",
     {},
     {"M9.5 8 L18 8 C19.4 8 20 8.6 20 10 L20 18.5 C20 19.9 19.4 20.5 18 20.5 L9.5 20.5 C8.1 20.5 7.5 19.9 7.5 18.5 L7.5 10 C7.5 8.6 8.1 8 9.5 8 Z M4 14.5 L4 5.5 C4 4.1 4.6 3.5 6 3.5 L15 3.5", {}, {}, {}}},
    {Icon::Trash, "Trash",
     {},
     {"M4 6.5 L20 6.5 M9 6.5 L9 4.5 C9 3.6 9.4 3.2 10.3 3.2 L13.7 3.2 C14.6 3.2 15 3.6 15 4.5 L15 6.5 M6 6.5 L6.8 18.6 C6.9 20.1 7.6 20.8 9.1 20.8 L14.9 20.8 C16.4 20.8 17.1 20.1 17.2 18.6 L18 6.5 M10 10.5 L10.3 16.8 M14 10.5 L13.7 16.8", {}, {}, {}}},
    {Icon::Pencil, "Pencil",
     {},
     {"M4 20 L5 15.5 L16 4.5 C16.8 3.7 18 3.7 18.8 4.5 L19.5 5.2 C20.3 6 20.3 7.2 19.5 8 L8.5 19 Z M14 6.5 L17.5 10", {}, {}, {}}},
    {Icon::Folder, "Folder",
     {},
     {"M3 7 C3 5.6 3.6 5 5 5 L8.6 5 C9.4 5 9.9 5.2 10.4 5.8 L11.6 7 L19 7 C20.4 7 21 7.6 21 9 L21 17 C21 18.4 20.4 19 19 19 L5 19 C3.6 19 3 18.4 3 17 Z", {}, {}, {}}},
    {Icon::Camera, "Camera",
     {},
     {"M3 9 C3 7.6 3.6 7 5 7 L7.5 7 L9 4.8 L15 4.8 L16.5 7 L19 7 C20.4 7 21 7.6 21 9 L21 17.5 C21 18.9 20.4 19.5 19 19.5 L5 19.5 C3.6 19.5 3 18.9 3 17.5 Z M15.6 13 A3.6 3.6 0 1 1 8.4 13 A3.6 3.6 0 1 1 15.6 13 Z", {}, {}, {}}},
    {Icon::Photo, "Photo",
     {},
     {"M5.5 4.5 L18.5 4.5 C20.2 4.5 21 5.3 21 7 L21 17 C21 18.7 20.2 19.5 18.5 19.5 L5.5 19.5 C3.8 19.5 3 18.7 3 17 L3 7 C3 5.3 3.8 4.5 5.5 4.5 Z M3.5 17 L8.5 12 L12 15.5 L15.5 12.5 L20.5 17.2 M10 8.8 A1.5 1.5 0 1 1 7 8.8 A1.5 1.5 0 1 1 10 8.8 Z", {}, {}, {}}},
    {Icon::Music, "Music",
     {"M9 17.5 A3 3 0 1 1 3 17.5 A3 3 0 1 1 9 17.5 Z",
      "M20 15.5 A3 3 0 1 1 14 15.5 A3 3 0 1 1 20 15.5 Z",
      {}, {}},
     {"M8 17.5 L8 6 L19 3.8 L19 15.5", {}, {}, {}}},
    {Icon::Phone, "Phone",
     {"M7 3 C6 2.8 5 3.3 4.2 4.3 C2.6 6.3 3.2 10.3 8.4 15.6 C13.7 20.8 17.7 21.4 19.7 19.8 C20.7 19 21.2 18 21 17 C20.9 16.4 20.5 16 20 15.7 L17 13.9 C16.1 13.4 15.3 13.5 14.6 14.2 L13.6 15.2 C12.6 14.7 11.6 13.9 10.8 13.2 C10.1 12.4 9.3 11.4 8.8 10.4 L9.8 9.4 C10.5 8.7 10.6 7.9 10.1 7 L8.3 4 C8 3.5 7.6 3.1 7 3 Z", {}, {}, {}},
     {}},
    {Icon::Mail, "Mail",
     {},
     {"M5.5 5 L18.5 5 C20.2 5 21 5.8 21 7.5 L21 16.5 C21 18.2 20.2 19 18.5 19 L5.5 19 C3.8 19 3 18.2 3 16.5 L3 7.5 C3 5.8 3.8 5 5.5 5 Z M3.5 7 L10.6 12.6 C11.5 13.3 12.5 13.3 13.4 12.6 L20.5 7", {}, {}, {}}},
    {Icon::Sun, "Sun",
     {},
     {"M16 12 A4 4 0 1 1 8 12 A4 4 0 1 1 16 12 Z M12 2.5 L12 4.3 M12 19.7 L12 21.5 M2.5 12 L4.3 12 M19.7 12 L21.5 12 M5.3 5.3 L6.5 6.5 M17.5 17.5 L18.7 18.7 M18.7 5.3 L17.5 6.5 M6.5 17.5 L5.3 18.7", {}, {}, {}}},
    {Icon::Moon, "Moon",
     {"M20.4 14.6 C19.3 15.1 18.2 15.3 17 15.3 C12.4 15.3 8.7 11.6 8.7 7 C8.7 5.8 8.9 4.7 9.4 3.6 C9.7 2.9 9 2.3 8.4 2.6 C4.9 4.1 2.6 7.5 2.6 11.6 C2.6 17 7 21.4 12.4 21.4 C16.5 21.4 19.9 19.1 21.4 15.6 C21.7 15 21.1 14.3 20.4 14.6 Z", {}, {}, {}},
     {}},
    {Icon::Wifi, "Wifi",
     {"M13.5 19.4 A1.5 1.5 0 1 1 10.5 19.4 A1.5 1.5 0 1 1 13.5 19.4 Z", {}, {}, {}},
     {"M2.5 9.5 C8 4.2 16 4.2 21.5 9.5 M5.8 13 C9.5 9.6 14.5 9.6 18.2 13 M9 16.3 C10.8 14.8 13.2 14.8 15 16.3", {}, {}, {}}},
    {Icon::Bluetooth, "Bluetooth",
     {},
     {"M7 7.5 L17 16.5 L12 21 L12 3 L17 7.5 L7 16.5", {}, {}, {}}},
    {Icon::Plane, "Plane",
     {"M21.5 12 C21.5 11 20.6 10.5 19.5 10.5 L15 10.5 L10.6 3.6 C10.3 3.2 9.9 3 9.4 3 L8.4 3 C8 3 7.8 3.4 7.9 3.8 L9.8 10.5 L5.8 10.7 L4.3 8.7 C4.1 8.5 3.9 8.4 3.6 8.4 L2.9 8.4 C2.5 8.4 2.3 8.7 2.4 9.1 L3.2 12 L2.4 14.9 C2.3 15.3 2.5 15.6 2.9 15.6 L3.6 15.6 C3.9 15.6 4.1 15.5 4.3 15.3 L5.8 13.3 L9.8 13.5 L7.9 20.2 C7.8 20.6 8 21 8.4 21 L9.4 21 C9.9 21 10.3 20.8 10.6 20.4 L15 13.5 L19.5 13.5 C20.6 13.5 21.5 13 21.5 12 Z", {}, {}, {}},
     {}},
    {Icon::Volume, "Volume",
     {"M11.5 5.2 L7.2 8.8 L4.6 8.8 C3.5 8.8 2.8 9.5 2.8 10.6 L2.8 13.4 C2.8 14.5 3.5 15.2 4.6 15.2 L7.2 15.2 L11.5 18.8 C12.2 19.4 13.1 19 13.1 18 L13.1 6 C13.1 5 12.2 4.6 11.5 5.2 Z", {}, {}, {}},
     {"M16 9 C17.6 10.7 17.6 13.3 16 15 M18.8 6.4 C21.8 9.5 21.8 14.5 18.8 17.6", {}, {}, {}}},
    {Icon::Eye, "Eye",
     {},
     {"M2.5 12 C5 7.6 8.3 5.5 12 5.5 C15.7 5.5 19 7.6 21.5 12 C19 16.4 15.7 18.5 12 18.5 C8.3 18.5 5 16.4 2.5 12 Z M15 12 A3 3 0 1 1 9 12 A3 3 0 1 1 15 12 Z", {}, {}, {}}},
    {Icon::Info, "Info",
     {},
     {"M21 12 A9 9 0 1 1 3 12 A9 9 0 1 1 21 12 Z M12 11 L12 16.5", {}, {}, {}}},
    {Icon::Warning, "Warning",
     {},
     {"M10.4 4.6 C11.1 3.4 12.9 3.4 13.6 4.6 L21 17.4 C21.7 18.6 20.8 20.2 19.4 20.2 L4.6 20.2 C3.2 20.2 2.3 18.6 3 17.4 Z M12 9.5 L12 14", {}, {}, {}}},
    {Icon::Flash, "Flash",
     {"M13.4 2.6 L4.8 13 C4.3 13.6 4.6 14.2 5.4 14.2 L10.6 14.2 L8.9 20.8 C8.7 21.7 9.6 22.1 10.2 21.4 L19.2 10.8 C19.7 10.2 19.4 9.6 18.6 9.6 L13.4 9.6 L14.7 3.3 C14.9 2.4 14 1.9 13.4 2.6 Z", {}, {}, {}},
     {}},
    {Icon::Download, "Download",
     {},
     {"M12 4 L12 15.5 M7.5 11.5 L12 16 L16.5 11.5 M4.5 20 L19.5 20", {}, {}, {}}},
    {Icon::Link, "Link",
     {},
     {"M10 14 C11.5 15.5 13.5 15.5 15 14 L19 10 C20.6 8.4 20.6 6.4 19.1 4.9 C17.6 3.4 15.6 3.4 14 5 L12.5 6.5 M14 10 C12.5 8.5 10.5 8.5 9 10 L5 14 C3.4 15.6 3.4 17.6 4.9 19.1 C6.4 20.6 8.4 20.6 10 19 L11.5 17.5", {}, {}, {}}},
    {Icon::Sliders, "Sliders",
     {},
     {"M4 8 L11.5 8 M17.5 8 L20 8 M4 16 L6.5 16 M12.5 16 L20 16 M17.4 8 A2.9 2.9 0 1 1 11.6 8 A2.9 2.9 0 1 1 17.4 8 Z M12.4 16 A2.9 2.9 0 1 1 6.6 16 A2.9 2.9 0 1 1 12.4 16 Z", {}, {}, {}}},
    {Icon::Drop, "Drop",
     {"M12 2.6 C12.4 2.6 12.7 2.8 13 3.2 C16.4 7.4 18.9 11 18.9 14.6 C18.9 18.6 15.9 21.4 12 21.4 C8.1 21.4 5.1 18.6 5.1 14.6 C5.1 11 7.6 7.4 11 3.2 C11.3 2.8 11.6 2.6 12 2.6 Z", {}, {}, {}},
     {}},
    {Icon::Layers, "Layers",
     {},
     {"M12 3.5 L21 8.5 L12 13.5 L3 8.5 Z M3.5 12.5 L12 17.2 L20.5 12.5 M3.5 16.3 L12 21 L20.5 16.3", {}, {}, {}}},
    {Icon::Keyboard, "Keyboard",
     {},
     {"M4.5 6 L19.5 6 C20.9 6 21.5 6.6 21.5 8 L21.5 16 C21.5 17.4 20.9 18 19.5 18 L4.5 18 C3.1 18 2.5 17.4 2.5 16 L2.5 8 C2.5 6.6 3.1 6 4.5 6 Z M6 10 L6.1 10 M9 10 L9.1 10 M12 10 L12.1 10 M15 10 L15.1 10 M18 10 L18.1 10 M8 14.2 L16 14.2", {}, {}, {}}},
    {Icon::Palette, "Palette",
     {"M8.6 11.5 A1.4 1.4 0 1 1 5.8 11.5 A1.4 1.4 0 1 1 8.6 11.5 Z",
      "M11.3 7.4 A1.4 1.4 0 1 1 8.5 7.4 A1.4 1.4 0 1 1 11.3 7.4 Z",
      "M16.1 7.8 A1.4 1.4 0 1 1 13.3 7.8 A1.4 1.4 0 1 1 16.1 7.8 Z",
      {}},
     {"M12 3 C7 3 3 7 3 12 C3 17 7 21 12 21 C13.3 21 14 20.2 14 19.2 C14 18 13 17.6 13 16.5 C13 15.5 13.8 15 15 15 L17 15 C19.3 15 21 13.4 21 11 C21 6.5 17 3 12 3 Z", {}, {}, {}}},
    {Icon::Window, "Window",
     {},
     {"M5.5 4.5 L18.5 4.5 C20.2 4.5 21 5.3 21 7 L21 17 C21 18.7 20.2 19.5 18.5 19.5 L5.5 19.5 C3.8 19.5 3 18.7 3 17 L3 7 C3 5.3 3.8 4.5 5.5 4.5 Z M3.2 9 L20.8 9", {}, {}, {}}},
    {Icon::Calendar, "Calendar",
     {},
     {"M5.5 5 L18.5 5 C20.2 5 21 5.8 21 7.5 L21 18 C21 19.7 20.2 20.5 18.5 20.5 L5.5 20.5 C3.8 20.5 3 19.7 3 18 L3 7.5 C3 5.8 3.8 5 5.5 5 Z M3.2 10 L20.8 10 M8 3 L8 6.5 M16 3 L16 6.5", {}, {}, {}}},
};
// clang-format on

}  // namespace

std::span<const Icon> all_icons() {
    // Ellipsis2 is a placeholder entry filtered out; see below.
    static constexpr std::array<Icon, 51> icons = {
        Icon::Check,     Icon::Close,        Icon::Plus,         Icon::Minus,     Icon::ChevronRight,
        Icon::ChevronLeft, Icon::ChevronDown, Icon::ChevronUp,   Icon::ChevronsUpDown, Icon::Search,
        Icon::Home,      Icon::Grid,         Icon::Play,         Icon::Pause,     Icon::Forward,
        Icon::Backward,  Icon::Heart,        Icon::Star,         Icon::Bell,      Icon::User,
        Icon::Gear,      Icon::Ellipsis,     Icon::Share,        Icon::Copy,      Icon::Trash,
        Icon::Pencil,    Icon::Folder,       Icon::Camera,       Icon::Photo,     Icon::Music,
        Icon::Phone,     Icon::Mail,         Icon::Sun,          Icon::Moon,      Icon::Wifi,
        Icon::Bluetooth, Icon::Plane,        Icon::Volume,       Icon::Eye,       Icon::Info,
        Icon::Warning,   Icon::Flash,        Icon::Download,     Icon::Link,      Icon::Sliders,
        Icon::Drop,      Icon::Layers,       Icon::Keyboard,     Icon::Palette,   Icon::Window,
        Icon::Calendar,
    };
    return std::span<const Icon>(icons.data(), icons.size());
}

std::string_view icon_name(Icon icon) {
    for (const IconDef& d : ICONS) {
        if (d.icon == icon) return d.name;
    }
    return "";
}

IconRaster rasterize_icon(Icon icon, std::uint32_t px) {
    const std::uint32_t n = px == 0 ? 1 : px;
    IconRaster out;
    out.data.assign(static_cast<std::size_t>(n) * n, 0);
    out.w = n;
    out.h = n;
    const float scale = static_cast<float>(n) / 24.0f;
    std::vector<float> cover(out.data.size(), 0.0f);

    for (const IconDef& d : ICONS) {
        if (d.icon != icon) continue;
        for (const char* path : d.fills) {
            if (!path) continue;
            PathPart part;
            part.stroke = false;
            Parser parser(path);
            parser.run(part);
            const std::vector<Point> flat = flatten(part, scale);
            fill_polygon(flat, cover, static_cast<int>(n), static_cast<int>(n));
        }
        for (const char* path : d.strokes) {
            if (!path) continue;
            PathPart part;
            part.stroke = true;
            Parser parser(path);
            parser.run(part);
            const std::vector<Point> flat = flatten(part, scale);
            // Each subpath is stroked independently.
            std::size_t i = 0;
            while (i < flat.size()) {
                if (std::isnan(flat[i].x)) {
                    ++i;
                    continue;
                }
                std::size_t j = i;
                while (j + 1 < flat.size() && !std::isnan(flat[j + 1].x)) ++j;
                stroke_polyline(
                    flat.data() + i,
                    j - i + 1,
                    1.9f * 0.5f * scale,
                    cover,
                    static_cast<int>(n),
                    static_cast<int>(n));
                i = j + 1;
            }
        }
        break;
    }

    for (std::size_t k = 0; k < out.data.size(); ++k) {
        out.data[k] = static_cast<std::uint8_t>(
            std::min(255.0f, std::max(0.0f, cover[k] * 255.0f + 0.5f)));
    }
    return out;
}

}  // namespace fluido
