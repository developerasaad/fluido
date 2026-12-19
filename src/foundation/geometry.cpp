// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/foundation/geometry.hpp>

#include <cmath>

namespace fluido {

namespace {

// Rounds half away from zero, in double precision.
std::uint32_t round_to_pixel(double value) {
    return static_cast<std::uint32_t>(
        value >= 0.0 ? value + 0.5 : value - 0.5);
}

} // namespace

Result<PixelSize> to_pixel_size(const Size& logical, const Scale& scale) {
    if (!scale.is_valid()) {
        return std::unexpected(Error{
            ErrorCode::InvalidArgument,
            "to_pixel_size: scale must be finite and positive"});
    }
    if (!logical.is_valid()) {
        return std::unexpected(Error{
            ErrorCode::InvalidArgument,
            "to_pixel_size: logical size must be finite and nonnegative"});
    }
    const double max_pixel = double(UINT32_MAX);
    const double width = double(logical.width) * double(scale.value);
    const double height = double(logical.height) * double(scale.value);
    // Products of finite inputs can overflow to infinity or beyond the
    // uint32 extent; both are rejected rather than truncated.
    if (!(width >= 0.0) || !(width <= max_pixel) || !(height >= 0.0) ||
        !(height <= max_pixel)) {
        return std::unexpected(Error{
            ErrorCode::InvalidArgument,
            "to_pixel_size: scaled extent overflows the pixel range"});
    }
    return PixelSize{round_to_pixel(width), round_to_pixel(height)};
}

Size to_logical_size(const PixelSize& pixels, const Scale& scale) noexcept {
    return Size{float(double(pixels.width) / double(scale.value)),
                float(double(pixels.height) / double(scale.value))};
}

} // namespace fluido
