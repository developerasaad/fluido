// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Kinds of duration curves. Linear, EaseIn, EaseOut and EaseInOut are
// analytic; CubicBezier solves the normalized two-control-point Bezier
// with a bounded bisection search. All evaluate a progress in [0, 1] to
// an eased progress in [0, 1] with a monotonic mapping.
enum class CurveKind {
    Linear,
    EaseIn,
    EaseOut,
    EaseInOut,
    CubicBezier,
};

// One shared duration curve definition. CubicBezier control points x1/x2
// must lie in [0, 1] so the time mapping is invertible; y1/y2 may reach
// outside [0, 1] and the result is clamped to [0, 1].
class DurationCurve {
public:
    constexpr DurationCurve() = default;

    static constexpr DurationCurve linear() noexcept { return {}; }
    static constexpr DurationCurve ease_in() noexcept {
        return DurationCurve(CurveKind::EaseIn);
    }
    static constexpr DurationCurve ease_out() noexcept {
        return DurationCurve(CurveKind::EaseOut);
    }
    static constexpr DurationCurve ease_in_out() noexcept {
        return DurationCurve(CurveKind::EaseInOut);
    }
    // Checked custom curve: finite control points with x1/x2 in [0, 1].
    static constexpr DurationCurve cubic_bezier(float x1, float y1, float x2,
                                                 float y2) noexcept {
        return DurationCurve(CurveKind::CubicBezier, x1, y1, x2, y2);
    }

    constexpr CurveKind kind() const noexcept { return kind_; }

    // Eases progress p (expected in [0, 1]; clamped) to the curve value.
    [[nodiscard]] FLUIDO_API double evaluate(double progress)
        const noexcept;

    // Whether the parameters form a valid curve.
    constexpr bool is_valid() const noexcept {
        switch (kind_) {
        case CurveKind::Linear:
        case CurveKind::EaseIn:
        case CurveKind::EaseOut:
        case CurveKind::EaseInOut:
            return true;
        case CurveKind::CubicBezier:
            return x1_ == x1_ && y1_ == y1_ && x2_ == x2_ && y2_ == y2_ &&
                   x1_ >= 0.0F && x1_ <= 1.0F && x2_ >= 0.0F && x2_ <= 1.0F;
        }
        return false;
    }

    friend constexpr bool operator==(const DurationCurve& a,
                                     const DurationCurve& b) noexcept {
        return a.kind_ == b.kind_ && a.x1_ == b.x1_ && a.y1_ == b.y1_ &&
               a.x2_ == b.x2_ && a.y2_ == b.y2_;
    }
    friend constexpr bool operator!=(const DurationCurve& a,
                                      const DurationCurve& b) noexcept {
        return !(a == b);
    }

private:
    constexpr DurationCurve(CurveKind kind) noexcept : kind_(kind) {}
    constexpr DurationCurve(CurveKind kind, float x1, float y1, float x2,
                            float y2) noexcept
        : kind_(kind), x1_(x1), y1_(y1), x2_(x2), y2_(y2) {}

    CurveKind kind_ = CurveKind::Linear;
    float x1_ = 0.0F;
    float y1_ = 0.0F;
    float x2_ = 1.0F;
    float y2_ = 1.0F;
};

} // namespace fluido
