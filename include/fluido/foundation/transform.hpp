// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <fluido/foundation/geometry.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Affine transform of logical points. Applied to a point as
//     x' = m11*x + m12*y + dx
//     y' = m21*x + m22*y + dy
// Composition (a * b) applies b first, then a: (a * b)(p) == a(b(p)).
// A non-finite or singular transform is not usable for hit testing: the
// owner treats a failed inversion as noninteractive instead of guessing a
// substitute matrix.
class Transform {
public:
    constexpr Transform() = default;

    static constexpr Transform identity() noexcept {
        return Transform(1.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F);
    }
    static constexpr Transform translation(float dx, float dy) noexcept {
        return Transform(1.0F, 0.0F, 0.0F, 1.0F, dx, dy);
    }
    static constexpr Transform scaling(float sx, float sy) noexcept {
        return Transform(sx, 0.0F, 0.0F, sy, 0.0F, 0.0F);
    }
    // Counter-clockwise rotation in radians, around the local origin.
    FLUIDO_API static Transform rotation(float radians);
    // Explicit component construction; finite input is the caller's
    // responsibility, checked with is_finite().
    static constexpr Transform from_rows(float m11, float m12, float m21,
                                         float m22, float dx,
                                         float dy) noexcept {
        return Transform(m11, m12, m21, m22, dx, dy);
    }

    constexpr Point map(const Point& point) const noexcept {
        return Point{m11_ * point.x + m12_ * point.y + dx_,
                     m21_ * point.x + m22_ * point.y + dy_};
    }

    constexpr Transform operator*(const Transform& other) const noexcept {
        return Transform(m11_ * other.m11_ + m12_ * other.m21_,
                         m11_ * other.m12_ + m12_ * other.m22_,
                         m21_ * other.m11_ + m22_ * other.m21_,
                         m21_ * other.m12_ + m22_ * other.m22_,
                         m11_ * other.dx_ + m12_ * other.dy_ + dx_,
                         m21_ * other.dx_ + m22_ * other.dy_ + dy_);
    }

    constexpr float m11() const noexcept { return m11_; }
    constexpr float m12() const noexcept { return m12_; }
    constexpr float m21() const noexcept { return m21_; }
    constexpr float m22() const noexcept { return m22_; }
    constexpr float dx() const noexcept { return dx_; }
    constexpr float dy() const noexcept { return dy_; }

    constexpr bool is_identity() const noexcept {
        return *this == identity();
    }
    constexpr bool is_finite() const noexcept {
        return std::isfinite(m11_) && std::isfinite(m12_) &&
               std::isfinite(m21_) && std::isfinite(m22_) &&
               std::isfinite(dx_) && std::isfinite(dy_);
    }

    // Inverse transform, or InvalidArgument when the transform is singular
    // or non-finite.
    [[nodiscard]] FLUIDO_API Result<Transform> inverted() const;

    friend constexpr bool operator==(const Transform& a,
                                     const Transform& b) noexcept {
        return a.m11_ == b.m11_ && a.m12_ == b.m12_ && a.m21_ == b.m21_ &&
               a.m22_ == b.m22_ && a.dx_ == b.dx_ && a.dy_ == b.dy_;
    }
    friend constexpr bool operator!=(const Transform& a,
                                     const Transform& b) noexcept {
        return !(a == b);
    }

private:
    constexpr Transform(float m11, float m12, float m21, float m22, float dx,
                        float dy) noexcept
        : m11_(m11), m12_(m12), m21_(m21), m22_(m22), dx_(dx), dy_(dy) {}

    float m11_ = 1.0F;
    float m12_ = 0.0F;
    float m21_ = 0.0F;
    float m22_ = 1.0F;
    float dx_ = 0.0F;
    float dy_ = 0.0F;
};

} // namespace fluido
