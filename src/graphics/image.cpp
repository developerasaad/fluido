// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/graphics/image.hpp>

#include <limits>

namespace fluido {

namespace {

// Maximum pixels per image (16384 x 16384 would be 1 GiB of RGBA16Float;
// keep the bounded working set an order below the adapter limits this
// phase exercises).
constexpr std::uint64_t kMaxImagePixels = 64ull * 1024ull * 1024ull;
constexpr std::uint64_t kMaxImageEdge = 16384ull;
constexpr std::uint64_t kMaxStride = std::numeric_limits<std::uint32_t>::max();

} // namespace

Result<void> ImagePixels::validate() const noexcept {
    if (size.is_empty()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "ImagePixels: dimensions must be nonzero (got " +
                std::to_string(size.width) + "x" +
                std::to_string(size.height) + ")"));
    }
    if (std::uint64_t(size.width) > kMaxImageEdge ||
        std::uint64_t(size.height) > kMaxImageEdge) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "ImagePixels: an edge exceeds the 16384 limit"));
    }
    if (std::uint64_t(size.width) * std::uint64_t(size.height) >
        kMaxImagePixels) {
        return std::unexpected(Error(
            ErrorCode::OutOfMemory,
            "ImagePixels: pixel count exceeds the bounded image budget"));
    }
    if (format != ImageFormat::Rgba8Srgb) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "ImagePixels: only Rgba8Srgb is implemented in this phase"));
    }
    if (alpha != ImageAlpha::Straight && alpha != ImageAlpha::Premultiplied) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "ImagePixels: invalid alpha convention value"));
    }
    if (data.empty()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument, "ImagePixels: empty data"));
    }
    const std::uint64_t row_bytes =
        std::uint64_t(size.width) * 4ull; // Rgba8Srgb bytes per texel
    if (stride < row_bytes || std::uint64_t(stride) > kMaxStride) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "ImagePixels: stride " + std::to_string(stride) +
                " does not fit a " + std::to_string(size.width) +
                "-texel row"));
    }
    // Exact payload: stride covers every row but the last; the last row
    // needs its width's worth of bytes. Checked in uint64 to reject
    // overflowed sizes instead of truncating them.
    const std::uint64_t last_row = std::uint64_t(size.height) - 1ull;
    const std::uint64_t required =
        std::uint64_t(stride) * last_row + row_bytes;
    if (std::uint64_t(data.size()) < required) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "ImagePixels: payload " + std::to_string(data.size()) +
                " bytes is smaller than the required " +
                std::to_string(required) + " for " +
                std::to_string(size.width) + "x" +
                std::to_string(size.height) + " at stride " +
                std::to_string(stride)));
    }
    return {};
}

} // namespace fluido
