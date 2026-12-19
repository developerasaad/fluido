// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "images.hpp"

#include <fluido/foundation/color.hpp>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace fluido::graphics::dawn_backend {

namespace {

// IEEE-754 binary16 encoding of a finite float with round-to-nearest.
// Color channels are finite by construction; infinities and NaN clamp to
// the finite half range instead of producing undefined representations.
std::uint16_t to_half(float value) {
    const float clamped =
        std::fmin(std::fmax(value, -65504.0F), 65504.0F);
    if (clamped == 0.0F) {
        return std::signbit(clamped) ? 0x8000u : 0x0000u;
    }
    const bool negative = clamped < 0.0F;
    const float magnitude = std::fabs(clamped);
    int exponent = 0;
    const float normalized = std::frexp(magnitude, &exponent); // [0.5, 1)
    std::uint16_t bits = 0;
    if (exponent < -14) {
        // Half subnormal: magnitude = mantissa * 2^-24.
        const float scaled = magnitude * 8388608.0F; // 2^23
        const float rounded = std::nearbyint(scaled);
        std::uint32_t mantissa = static_cast<std::uint32_t>(rounded);
        if (mantissa > 1023u) {
            // Rounded into the normal range: minimum normal half.
            bits = 0x0400u; // exponent field 1, mantissa 0
        } else {
            bits = static_cast<std::uint16_t>(mantissa);
        }
    } else if (exponent > 15) {
        bits = 0x7BFFu; // largest finite half
    } else {
        // Normal half: (1 + m/1024) * 2^(field - 15), field = exponent + 14.
        const float mantissa_value = (2.0F * normalized - 1.0F) * 1024.0F;
        std::uint32_t mantissa =
            static_cast<std::uint32_t>(std::nearbyint(mantissa_value));
        std::uint32_t field = static_cast<std::uint32_t>(exponent + 14);
        if (mantissa == 1024u) {
            mantissa = 0;
            ++field;
        }
        bits = static_cast<std::uint16_t>((field << 10) | mantissa);
    }
    return static_cast<std::uint16_t>((negative ? 0x8000u : 0x0000u) | bits);
}

} // namespace

Result<Image> ImageRegistry::create(WGPUDevice device, WGPUQueue queue,
                                    const ImagePixels& pixels) {
    const Result<void> valid = pixels.validate();
    if (!valid.has_value()) {
        return std::unexpected(valid.error());
    }

    // Boundary conversion: decoded sRGB bytes become linear premultiplied
    // RGBA16Float texels; the GPU never filters encoded color.
    const std::size_t texel_bytes = 8;
    const std::uint64_t upload_bytes =
        std::uint64_t(pixels.size.width) * pixels.size.height * texel_bytes;
    if (upload_bytes > 64ull * 1024ull * 1024ull) {
        return std::unexpected(Error(
            ErrorCode::OutOfMemory,
            "image staging payload exceeds the bounded budget"));
    }
    std::vector<std::uint16_t> staging(
        std::size_t(pixels.size.width) * pixels.size.height * 4, 0);
    for (std::uint32_t y = 0; y < pixels.size.height; ++y) {
        const std::byte* row =
            pixels.data.data() + std::size_t(y) * pixels.stride;
        const auto* rgba = reinterpret_cast<const unsigned char*>(row);
        for (std::uint32_t x = 0; x < pixels.size.width; ++x) {
            const Color color = pixels.alpha == ImageAlpha::Straight
                                    ? Color::from_srgb8(rgba[x * 4 + 0],
                                                        rgba[x * 4 + 1],
                                                        rgba[x * 4 + 2],
                                                        rgba[x * 4 + 3])
                                    : Color::from_srgb8_premultiplied(
                                          rgba[x * 4 + 0], rgba[x * 4 + 1],
                                          rgba[x * 4 + 2], rgba[x * 4 + 3]);
            const std::size_t at =
                (std::size_t(y) * pixels.size.width + x) * 4;
            staging[at + 0] = to_half(color.red());
            staging[at + 1] = to_half(color.green());
            staging[at + 2] = to_half(color.blue());
            staging[at + 3] = to_half(color.alpha());
        }
    }

    WGPUTextureDescriptor texture_desc{};
    texture_desc.label = sv("image");
    texture_desc.usage = WGPUTextureUsage_TextureBinding |
                          WGPUTextureUsage_CopyDst;
    texture_desc.dimension = WGPUTextureDimension_2D;
    texture_desc.size = {pixels.size.width, pixels.size.height, 1};
    texture_desc.format = WGPUTextureFormat_RGBA16Float;
    texture_desc.mipLevelCount = 1;
    texture_desc.sampleCount = 1;
    TextureHandle texture(wgpuDeviceCreateTexture(device, &texture_desc));
    if (!texture) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure, "image texture creation failed"));
    }
    TextureViewHandle view(
        wgpuTextureCreateView(texture.get(), nullptr));
    if (!view) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure, "image texture view creation failed"));
    }

    WGPUTexelCopyTextureInfo destination{};
    destination.texture = texture.get();
    destination.mipLevel = 0;
    destination.origin = {0, 0, 0};
    destination.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferLayout layout{};
    layout.offset = 0;
    layout.bytesPerRow = pixels.size.width * texel_bytes;
    layout.rowsPerImage = pixels.size.height;
    const WGPUExtent3D copy_size{pixels.size.width, pixels.size.height, 1};
    wgpuQueueWriteTexture(queue, &destination, staging.data(),
                          staging.size() * sizeof(std::uint16_t), &layout,
                          &copy_size);

    const ImageId id(next_slot_, next_generation_);
    Stored stored;
    stored.id = id;
    stored.size = pixels.size;
    stored.texture = std::move(texture);
    stored.view = std::move(view);
    ++next_slot_;
    images_.emplace(id, std::move(stored));
    return Image(id, pixels.size, pixels.alpha);
}

Result<void> ImageRegistry::release(const Image& image) {
    const auto it = images_.find(image.id());
    if (it == images_.end() || it->second.retired) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle, missing_image_message(image.id())));
    }
    it->second.retired = true;
    return {};
}

void ImageRegistry::destroy_retired(std::uint64_t completed_submission) {
    for (auto it = images_.begin(); it != images_.end();) {
        if (it->second.retired &&
            it->second.last_used_submission <= completed_submission) {
            it = images_.erase(it);
        } else {
            ++it;
        }
    }
}

const ImageRegistry::Stored* ImageRegistry::find(ImageId id) const {
    const auto it = images_.find(id);
    return it == images_.end() ? nullptr : &it->second;
}

ImageRegistry::Stored* ImageRegistry::find_mutable(ImageId id) {
    const auto it = images_.find(id);
    return it == images_.end() ? nullptr : &it->second;
}

std::string ImageRegistry::missing_image_message(ImageId id) const {
    return "image handle slot " + std::to_string(id.slot()) + " generation " +
           std::to_string(id.generation()) + " is not an alive image";
}

} // namespace fluido::graphics::dawn_backend
