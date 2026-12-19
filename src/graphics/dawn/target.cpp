// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "target.hpp"

namespace fluido::graphics::dawn_backend {

Result<WGPUTextureFormat> target_texture_format(TargetFormat format) {
    switch (format) {
    case TargetFormat::Rgba8SrgbEncoded:
        // The single output conversion happens in the shader, so the
        // attachment stores the encoded bytes verbatim: a plain unorm
        // attachment, no format-level transfer conversion.
        return WGPUTextureFormat_RGBA8Unorm;
    case TargetFormat::Rgba16FloatLinear:
        return WGPUTextureFormat_RGBA16Float;
    }
    return std::unexpected(Error(
        ErrorCode::InvalidArgument, "invalid target format value"));
}

Result<TargetImpl> create_target_impl(WGPUDevice device,
                                      const TargetDescriptor& descriptor,
                                      std::uint32_t generation) {
    if (descriptor.extent.is_empty()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "RenderTarget: extent must be nonempty"));
    }
    const Result<WGPUTextureFormat> texture_format =
        target_texture_format(descriptor.format);
    if (!texture_format.has_value()) {
        return std::unexpected(texture_format.error());
    }

    TargetImpl impl;
    WGPUTextureDescriptor desc{};
    desc.label = sv("render-target");
    desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc |
                 WGPUTextureUsage_TextureBinding;
    desc.dimension = WGPUTextureDimension_2D;
    desc.size = {descriptor.extent.width, descriptor.extent.height, 1};
    desc.format = texture_format.value();
    desc.mipLevelCount = 1;
    desc.sampleCount = 1;
    impl.texture = TextureHandle(wgpuDeviceCreateTexture(device, &desc));
    if (!impl.texture) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure, "target texture creation failed"));
    }
    impl.view = TextureViewHandle(wgpuTextureCreateView(impl.texture.get(), nullptr));
    if (!impl.view) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure, "target texture view creation failed"));
    }
    impl.metadata.extent = descriptor.extent;
    impl.metadata.format = descriptor.format;
    impl.metadata.alpha = descriptor.alpha;
    impl.metadata.device_generation = generation;
    return impl;
}

} // namespace fluido::graphics::dawn_backend
