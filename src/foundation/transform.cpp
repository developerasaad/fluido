// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/foundation/transform.hpp>

#include <cmath>

namespace fluido {

Transform Transform::rotation(float radians) {
    return Transform::from_rows(std::cos(radians), -std::sin(radians),
                                std::sin(radians), std::cos(radians), 0.0F,
                                0.0F);
}

Result<Transform> Transform::inverted() const {
    if (!is_finite()) {
        return std::unexpected(Error{
            ErrorCode::InvalidArgument,
            "Transform::inverted: transform has non-finite components"});
    }
    const double det = double(m11_) * double(m22_) - double(m12_) * double(m21_);
    if (det == 0.0 || !std::isfinite(det)) {
        return std::unexpected(Error{
            ErrorCode::InvalidArgument,
            "Transform::inverted: transform is singular"});
    }
    // Inverse in double precision; the float roundtrip is exact for the
    // translation of well-conditioned matrices and the residual shows up as
    // a tiny numeric tolerance in the caller's tests.
    const double inv_m11 = double(m22_) / det;
    const double inv_m12 = -double(m12_) / det;
    const double inv_m21 = -double(m21_) / det;
    const double inv_m22 = double(m11_) / det;
    const double inv_dx = -(inv_m11 * double(dx_) + inv_m12 * double(dy_));
    const double inv_dy = -(inv_m21 * double(dx_) + inv_m22 * double(dy_));
    return Transform::from_rows(float(inv_m11), float(inv_m12), float(inv_m21),
                                float(inv_m22), float(inv_dx), float(inv_dy));
}

} // namespace fluido
