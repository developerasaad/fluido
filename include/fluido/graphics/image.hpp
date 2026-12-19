// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include <fluido/foundation/error.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

namespace detail {
struct ImageIdTag {};
} // namespace detail

// Checked identity of an image resource issued by a Renderer. Slot 0 is
// never issued; a stale handle fails lookup at render time.
using ImageId = detail::SlotGenerationId<detail::ImageIdTag>;

// Storage encoding of decoded pixel input. Rgba8Srgb carries sRGB-encoded
// bytes; the renderer decodes them to linear premultiplied storage at the
// upload boundary, so filtering and composition happen in linear light.
enum class ImageFormat {
    Rgba8Srgb,
};

// Alpha convention of ImagePixels input data. Straight input is
// unassociated; Premultiplied input already carries alpha-weighted color.
enum class ImageAlpha {
    Straight,
    Premultiplied,
};

// Decoded-pixel input of Renderer::create_image. The data span is consumed
// (copied) during the call and never retained. stride is the byte distance
// between rows; validation checks dimensions, stride, overflow of the total
// payload size and a nonempty data pointer.
struct ImagePixels {
    PixelSize size{};
    std::uint32_t stride = 0;
    ImageFormat format = ImageFormat::Rgba8Srgb;
    ImageAlpha alpha = ImageAlpha::Straight;
    std::span<const std::byte> data{};

    // Checked against the declared dimensions: 4 bytes per texel for
    // Rgba8Srgb, stride at least one row, total size within a bounded
    // product (checked multiplication), data covering exactly stride *
    // (height - 1) + width * 4 bytes or more.
    [[nodiscard]] FLUIDO_API Result<void> validate() const noexcept;
};

// A checked image resource handle returned by Renderer::create_image. The
// renderer owns the GPU resource; the handle is a value that names it and
// carries the declared metadata. The default handle is invalid.
class Image {
public:
    Image() = default;

    // A handle value naming an image resource. The renderer issues live
    // handles through create_image; a constructed value that was never
    // issued (or a stale one) fails the render's checked lookup, exactly as
    // the identity handles of foundation behave against their registries.
    Image(ImageId id, PixelSize size, ImageAlpha alpha) noexcept
        : id_(id), size_(size), alpha_(alpha) {}

    bool is_valid() const noexcept { return id_.is_valid(); }
    ImageId id() const noexcept { return id_; }
    PixelSize size() const noexcept { return size_; }
    ImageAlpha alpha() const noexcept { return alpha_; }

    friend bool operator==(const Image& a, const Image& b) noexcept {
        return a.id_ == b.id_;
    }
    friend bool operator!=(const Image& a, const Image& b) noexcept {
        return !(a == b);
    }

private:
    ImageId id_{};
    PixelSize size_{};
    ImageAlpha alpha_ = ImageAlpha::Straight;
};

} // namespace fluido
