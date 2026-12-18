// Image decoding and encoding through the pinned stb headers.

#include "image_io.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#define STB_IMAGE_RESIZE_IMPLEMENTATION
#define STBIR_DEFAULT_FILTER_UPSAMPLE STBIR_FILTER_TRIANGLE
#define STBIR_DEFAULT_FILTER_DOWNSAMPLE STBIR_FILTER_TRIANGLE
#include "stb_image_resize2.h"

#include <cstdlib>

namespace fluido::showcase {

std::optional<DecodedImage> load_image(const std::string& path, std::uint32_t max_side) {
    int width = 0;
    int height = 0;
    int channels = 0;
    // stb flips nothing and gives 8-bit channels; 4 forces RGBA.
    stbi_uc* data = stbi_load(path.c_str(), &width, &height, &channels, 4);
    if (!data || width <= 0 || height <= 0) {
        if (data) {
            stbi_image_free(data);
        }
        return std::nullopt;
    }
    DecodedImage image;
    image.width = static_cast<std::uint32_t>(width);
    image.height = static_cast<std::uint32_t>(height);
    // Shrink so neither side is larger than max_side, like the reference's
    // resize call. The triangle filter is the stb resize default here.
    if (image.width > max_side || image.height > max_side) {
        float scale = static_cast<float>(max_side) / static_cast<float>(std::max(image.width, image.height));
        const std::uint32_t out_w =
            std::max<std::uint32_t>(1u, static_cast<std::uint32_t>(image.width * scale));
        const std::uint32_t out_h =
            std::max<std::uint32_t>(1u, static_cast<std::uint32_t>(image.height * scale));
        std::vector<std::uint8_t> out(static_cast<std::size_t>(out_w) * out_h * 4);
        unsigned char* ok = stbir_resize_uint8_linear(
            data, width, height, 0, out.data(), static_cast<int>(out_w),
            static_cast<int>(out_h), 0, STBIR_RGBA);
        stbi_image_free(data);
        if (!ok) {
            return std::nullopt;
        }
        image.width = out_w;
        image.height = out_h;
        image.rgba = std::move(out);
    } else {
        image.rgba.assign(
            data, data + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
        stbi_image_free(data);
    }
    return image;
}

bool save_png(const std::string& path, std::uint32_t width, std::uint32_t height,
              const std::uint8_t* rgba) {
    return stbi_write_png(
               path.c_str(), static_cast<int>(width), static_cast<int>(height), 4, rgba, 0)
        != 0;
}

bool allocations_available() {
    return false;
}

}  // namespace fluido::showcase
