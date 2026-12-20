// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 4 GPU text fixture (IMPLEMENTATION.txt 10.1/10.4): real shaping
// through the text system, glyph atlas upload and the glyph draw
// pipeline, read back from a rendered target. Verifies actual ink where
// the layout says it should be, at the device scales 1 and 2 and the
// text scale 1.5, and the negative paths (missing lease, invalid
// layouts). Requires a working Vulkan adapter (llvmpipe in CI); a
// missing device is a failure, never a silent skip.

#include "test_harness.hpp"
#include "fontconfig_source.hpp"

#include <cmath>
#include <vector>

#include <fluido/appearance/appearance.hpp>
#include <fluido/graphics/painter.hpp>
#include <fluido/graphics/renderer.hpp>
#include <fluido/text/text_system.hpp>

using namespace fluido;

namespace {

const SurfaceId kSurface{1, 1};

struct PixelRgba {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 0;
};

PixelRgba pixel_at(const CapturedImage& image, std::uint32_t x,
                   std::uint32_t y) {
    const std::size_t at = (std::size_t(y) * image.size.width + x) * 4;
    return PixelRgba{std::uint8_t(image.data[at + 0]),
                     std::uint8_t(image.data[at + 1]),
                     std::uint8_t(image.data[at + 2]),
                     std::uint8_t(image.data[at + 3])};
}

// Luminance mean of a pixel region.
double region_luminance(const CapturedImage& image, std::uint32_t x0,
                        std::uint32_t y0, std::uint32_t width,
                        std::uint32_t height) {
    double sum = 0.0;
    std::uint64_t count = 0;
    for (std::uint32_t y = y0; y < y0 + height && y < image.size.height;
         ++y) {
        for (std::uint32_t x = x0; x < x0 + width && x < image.size.width;
             ++x) {
            const PixelRgba pixel = pixel_at(image, x, y);
            sum += (0.299 * pixel.r + 0.587 * pixel.g + 0.114 * pixel.b);
            ++count;
        }
    }
    return count == 0 ? 0.0 : sum / double(count);
}

// Counts pixels darker than a threshold (text ink on a light canvas).
std::uint64_t dark_pixels(const CapturedImage& image, std::uint32_t x0,
                          std::uint32_t y0, std::uint32_t width,
                          std::uint32_t height) {
    std::uint64_t count = 0;
    for (std::uint32_t y = y0; y < y0 + height && y < image.size.height;
         ++y) {
        for (std::uint32_t x = x0; x < x0 + width && x < image.size.width;
             ++x) {
            const PixelRgba pixel = pixel_at(image, x, y);
            if (pixel.r < 128 && pixel.g < 128 && pixel.b < 128) {
                ++count;
            }
        }
    }
    return count;
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    // --- The glyph source: the real text system over the fixture font. ---
    auto text_created = TextSystem::create();
    if (!text_created.has_value()) {
        std::printf("text_render_tests: TextSystem creation failed: %s\n",
                    text_created.error().message().c_str());
        return 1;
    }
    std::unique_ptr<TextSystem> text = std::move(text_created.value());
    std::printf("font fixture: %s\n",
                text->default_face_identity().c_str());

    auto renderer_created = Renderer::create();
    if (!renderer_created.has_value()) {
        std::printf("text_render_tests: renderer creation failed: %s\n",
                    renderer_created.error().message().c_str());
        return 1;
    }
    std::unique_ptr<Renderer> renderer = std::move(renderer_created.value());

    const AppearanceSnapshot snapshot =
        AppearanceSnapshot::resolve(AppearancePreferences{}, 1);
    const TextStyle body = snapshot.text_style(TextRole::Body);

    const auto make_frame = [&](const std::string& content, float font_scale,
                                float device_scale, PixelSize extent,
                                bool with_lease) -> Result<RenderFrame> {
        const TextStyle style = body.scaled(font_scale);
        const Result<TextLayout> layout =
            text->layout(content, style, TextConstraints{});
        if (!layout.has_value()) {
            return std::unexpected(layout.error());
        }
        Painter painter;
        const Color ink = snapshot.colors().text_primary;
        painter.fill_rect(Rect{Point{}, Size{float(extent.width) /
                                                 device_scale,
                                             float(extent.height) /
                                                 device_scale}},
                          snapshot.colors().canvas);
        painter.draw_text(*layout, Point{8.0F, 8.0F}, ink);
        RenderFrameInfo info;
        info.surface = kSurface;
        info.scene_generation = 1;
        info.logical_size = Size{float(extent.width) / device_scale,
                                 float(extent.height) / device_scale};
        info.pixel_size = extent;
        info.scale = Scale{device_scale};
        info.full_damage = true;
        if (with_lease) {
            info.text_system = text.get();
        }
        return painter.finish(info);
    };

    const RenderOptions options{
        snapshot.colors().canvas,
    };

    // --- Text ink at scale 1 -------------------------------------------------
    {
        const PixelSize extent{160, 80};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);

        const Result<RenderFrame> frame =
            make_frame("Fluido glyphs", 1.0F, 1.0F, extent, true);
        CHECK(frame.has_value());
        const Result<Submission> submitted =
            renderer->render(*frame, target, options);
        CHECK(submitted.has_value());
        CHECK(submitted->stats().draws >= 2); // background + glyph run

        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK(read.has_value());
        // The canvas region above the text stays the background; the text
        // row carries dark ink (the foreground is near-black on the light
        // canvas of the default snapshot).
        const double canvas_above = region_luminance(*read, 0, 0, 160, 8);
        CHECK(canvas_above > 200.0);
        const std::uint64_t ink =
            dark_pixels(*read, 0, 10, 160, 30);
        CHECK(ink > 40);
        // The whole extent is not ink: the shape of the glyphs covers a
        // bounded fraction.
        CHECK(ink < 160 * 30);
    }

    // --- Text ink at device scale 2 --------------------------------------------
    {
        const PixelSize extent{320, 160};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);
        const Result<RenderFrame> frame =
            make_frame("Fluido glyphs", 1.0F, 2.0F, extent, true);
        CHECK(frame.has_value());
        const Result<Submission> submitted =
            renderer->render(*frame, target, options);
        CHECK(submitted.has_value());
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK(read.has_value());
        const std::uint64_t ink = dark_pixels(*read, 0, 20, 320, 60);
        CHECK(ink > 40);
    }

    // --- Text scale 1.5: larger glyphs produce more ink ---------------------------
    {
        const PixelSize extent{320, 160};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(target_result.has_value());
        RenderTarget plain_target = std::move(*target_result);
        auto big_target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(big_target_result.has_value());
        RenderTarget big_target = std::move(*big_target_result);

        const Result<RenderFrame> regular =
            make_frame("Fluido", 1.0F, 1.0F, extent, true);
        const Result<RenderFrame> enlarged =
            make_frame("Fluido", 1.5F, 1.0F, extent, true);
        CHECK(regular.has_value());
        CHECK(enlarged.has_value());
        CHECK(renderer->render(*regular, plain_target, options).has_value());
        CHECK(renderer->render(*enlarged, big_target, options).has_value());
        const Result<CapturedImage> plain_read =
            renderer->read_pixels(plain_target);
        const Result<CapturedImage> big_read =
            renderer->read_pixels(big_target);
        CHECK(plain_read.has_value());
        CHECK(big_read.has_value());
        const std::uint64_t plain_ink =
            dark_pixels(*plain_read, 0, 8, 320, 40);
        const std::uint64_t big_ink = dark_pixels(*big_read, 0, 8, 320, 40);
        CHECK(plain_ink > 0);
        CHECK(big_ink > plain_ink);
    }

    // --- Negative path: text draws without the frame's lease ----------------------
    {
        const PixelSize extent{160, 80};
        const Result<RenderFrame> no_lease =
            make_frame("Fluido", 1.0F, 1.0F, extent, false);
        CHECK(!no_lease.has_value());
        CHECK_EQ(no_lease.error().code(), ErrorCode::InvalidArgument);
    }

    // --- Negative path: an empty layout never records ----------------------------
    {
        Painter painter;
        painter.draw_text(TextLayout{}, Point{}, snapshot.colors().text_primary);
        RenderFrameInfo info;
        info.surface = kSurface;
        info.scene_generation = 1;
        info.logical_size = Size{160.0F, 80.0F};
        info.pixel_size = PixelSize{160, 80};
        info.scale = Scale{1.0F};
        info.full_damage = true;
        info.text_system = text.get();
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK(!frame.has_value());
    }

    // The embedding process finalizes the shared font state after the last
    // text system is gone (Fontconfig's global state is process-owned).
    text::finalize_process_fonts();
    return ::fluido::test::summary("text_render_tests");
}
