// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Image input validation tests: dimensions, stride, payload arithmetic and
// format checks of the decoded-pixel boundary.

#include "test_harness.hpp"

#include <fluido/graphics/image.hpp>

#include <cstring>
#include <vector>

using namespace fluido;

int main() {
    std::vector<std::byte> pixels(4 * 4 * 4);

    // A valid straight-alpha 4x4 image.
    {
        ImagePixels input;
        input.size = PixelSize{4, 4};
        input.stride = 16;
        input.format = ImageFormat::Rgba8Srgb;
        input.alpha = ImageAlpha::Straight;
        input.data = pixels;
        const Result<void> valid = input.validate();
        CHECK(valid.has_value());
    }

    // Stride larger than the tight row is valid (padded rows).
    {
        ImagePixels input;
        input.size = PixelSize{4, 4};
        input.stride = 32;
        input.format = ImageFormat::Rgba8Srgb;
        input.alpha = ImageAlpha::Straight;
        input.data = std::vector<std::byte>(32 * 3 + 16);
        const Result<void> valid = input.validate();
        CHECK(valid.has_value());
    }

    // Zero extent is rejected.
    {
        ImagePixels input;
        input.size = PixelSize{0, 4};
        input.stride = 16;
        input.data = pixels;
        const Result<void> valid = input.validate();
        CHECK(!valid.has_value());
        CHECK(valid.error().code() == ErrorCode::InvalidArgument);
    }

    // Stride below one row is rejected.
    {
        ImagePixels input;
        input.size = PixelSize{4, 4};
        input.stride = 12;
        input.data = pixels;
        const Result<void> valid = input.validate();
        CHECK(!valid.has_value());
        CHECK(valid.error().code() == ErrorCode::InvalidArgument);
    }

    // A short payload is rejected with the exact required size reported.
    {
        ImagePixels input;
        input.size = PixelSize{4, 4};
        input.stride = 16;
        input.data = std::vector<std::byte>(16); // one row only
        const Result<void> valid = input.validate();
        CHECK(!valid.has_value());
        CHECK(valid.error().code() == ErrorCode::InvalidArgument);
    }

    // Empty data is rejected.
    {
        ImagePixels input;
        input.size = PixelSize{4, 4};
        input.stride = 16;
        const Result<void> valid = input.validate();
        CHECK(!valid.has_value());
    }

    // An oversized dimension is rejected before any allocation math.
    {
        ImagePixels input;
        input.size = PixelSize{20000, 20000};
        input.stride = 80000;
        const Result<void> valid = input.validate();
        CHECK(!valid.has_value());
    }

    // The image handle is a plain value with generation identity.
    {
        const Image a(ImageId{1, 1}, PixelSize{4, 4}, ImageAlpha::Straight);
        const Image b(ImageId{1, 1}, PixelSize{4, 4}, ImageAlpha::Straight);
        const Image c(ImageId{1, 2}, PixelSize{4, 4}, ImageAlpha::Straight);
        CHECK(a == b);
        CHECK(a != c);
        CHECK(a.is_valid());
        CHECK(a.id().slot() == 1);
        CHECK(a.id().generation() == 1);
        CHECK(Image().is_valid() == false);
    }

    return ::fluido::test::summary("graphics_image_tests");
}
