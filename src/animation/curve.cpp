// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <cmath>

#include <fluido/animation/curve.hpp>

namespace fluido {

namespace {

// Normalized cubic Bezier with control points (0,0), (x1,y1), (x2,y2),
// (1,1). x(t) is strictly increasing when x1/x2 are in [0,1], so time can
// be inverted with a bounded bisection; the search is capped so a
// degenerate curve cannot spin.
constexpr int kMaxSolveSteps = 32;

struct Bezier {
    float x1 = 0.0F;
    float y1 = 0.0F;
    float x2 = 1.0F;
    float y2 = 1.0F;

    double x_at(double t) const noexcept {
        const double u = 1.0 - t;
        return 3.0 * u * u * t * x1 + 3.0 * u * t * t * x2 + t * t * t;
    }
    double y_at(double t) const noexcept {
        const double u = 1.0 - t;
        return 3.0 * u * u * t * y1 + 3.0 * u * t * t * y2 + t * t * t;
    }
};

} // namespace

double DurationCurve::evaluate(double progress) const noexcept {
    const double p = progress <= 0.0 ? 0.0
                    : progress >= 1.0 ? 1.0
                                      : progress;
    switch (kind_) {
    case CurveKind::Linear:
        return p;
    case CurveKind::EaseIn:
        return p * p * p;
    case CurveKind::EaseOut: {
        const double inv = 1.0 - p;
        return 1.0 - inv * inv * inv;
    }
    case CurveKind::EaseInOut: {
        if (p < 0.5) {
            return 4.0 * p * p * p;
        }
        const double inv = 2.0 - 2.0 * p;
        return 1.0 - inv * inv * inv / 2.0;
    }
    case CurveKind::CubicBezier: {
        if (!is_valid()) {
            return p;
        }
        const Bezier bezier{x1_, y1_, x2_, y2_};
        // Solve x(t) = p by bisection on the monotonic time mapping.
        double low = 0.0;
        double high = 1.0;
        double mid = p;
        for (int i = 0; i < kMaxSolveSteps; ++i) {
            mid = (low + high) * 0.5;
            const double x = bezier.x_at(mid);
            if (x < p) {
                low = mid;
            } else {
                high = mid;
            }
        }
        const double eased = bezier.y_at((low + high) * 0.5);
        return eased <= 0.0 ? 0.0 : eased >= 1.0 ? 1.0 : eased;
    }
    }
    return p;
}

} // namespace fluido
