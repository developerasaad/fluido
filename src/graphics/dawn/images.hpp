// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend header: the image resource registry. create() validates
// the decoded pixels, converts them at the boundary into linear
// premultiplied RGBA16Float texels and uploads them; release() retires the
// texture once the submissions referencing it complete.

#include <cstdint>
#include <unordered_map>
#include <vector>

#include <fluido/foundation/error.hpp>
#include <fluido/graphics/image.hpp>

#include "handles.hpp"

namespace fluido::graphics::dawn_backend {

class ImageRegistry {
public:
    // The image is uploaded with wgpuQueueWriteTexture at create; a later
    // render reads it through the texture view.
    struct Stored {
        ImageId id{};
        PixelSize size{};
        TextureHandle texture;
        TextureViewHandle view;
        // Source bind group of the image draws; created by the renderer
        // after upload with its sampler.
        BindGroupHandle group;
        // The submission counter of the last render that drew this image;
        // retirement waits for GPU completion of it.
        std::uint64_t last_used_submission = 0;
        bool retired = false;
    };

    ImageRegistry() = default;

    // Converts and uploads one image. The pixel data is consumed during the
    // call.
    [[nodiscard]] Result<Image> create(WGPUDevice device, WGPUQueue queue,
                                       const ImagePixels& pixels);

    // Marks the image retired; destroy_texture returns true when the GPU
    // work of the completed submissions has passed and the texture can be
    // released.
    [[nodiscard]] Result<void> release(const Image& image);
    void destroy_retired(std::uint64_t completed_submission);

    // Lookups used at render validation time.
    [[nodiscard]] const Stored* find(ImageId id) const;
    [[nodiscard]] Stored* find_mutable(ImageId id);
    [[nodiscard]] std::string missing_image_message(ImageId id) const;

    std::size_t alive_count() const noexcept { return images_.size(); }

private:
    std::uint32_t next_slot_ = 1;
    std::uint32_t next_generation_ = 1;
    std::unordered_map<ImageId, Stored> images_;
};

} // namespace fluido::graphics::dawn_backend
