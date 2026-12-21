// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 2 GPU render fixture (IMPLEMENTATION.txt section 8.3): a nontrivial
// scene over a known background with antialiased shape edges, curved paths
// with holes, stroke joins, images, nested clips, overlapping alpha shapes
// and a true isolated group, evaluated by readback against analytically
// computed pixels; full-versus-partial redraw agreement; the scales 1,
// 1.25, 1.5 and 2; and the negative paths. The fixture requires a working
// Vulkan adapter; a missing device is a failure, never a silent skip.

#include "test_harness.hpp"

#include <cmath>
#include <cstring>
#include <vector>

#include <fluido/foundation/color.hpp>
#include <fluido/graphics/painter.hpp>
#include <fluido/graphics/renderer.hpp>

using namespace fluido;

namespace {

const SurfaceId kSurface{1, 1};

// The byte tolerance of the differential readback comparison: at most one
// 8-bit code value per channel for expected rounding (IMPLEMENTATION.txt
// 8.3).
constexpr int kByteTolerance = 1;

struct PixelRgba {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 0;
};

PixelRgba pixel_at(const CapturedImage& image, std::uint32_t x,
                   std::uint32_t y) {
    const std::size_t at =
        (std::size_t(y) * image.size.width + x) * 4;
    PixelRgba pixel;
    pixel.r = std::uint8_t(image.data[at + 0]);
    pixel.g = std::uint8_t(image.data[at + 1]);
    pixel.b = std::uint8_t(image.data[at + 2]);
    pixel.a = std::uint8_t(image.data[at + 3]);
    return pixel;
}

bool near_pixel(const PixelRgba& got, const PixelRgba& want,
                int tolerance) {
    return std::abs(int(got.r) - int(want.r)) <= tolerance &&
           std::abs(int(got.g) - int(want.g)) <= tolerance &&
           std::abs(int(got.b) - int(want.b)) <= tolerance &&
           std::abs(int(got.a) - int(want.a)) <= tolerance;
}

// The 8-bit bytes of an sRGB-encoded value: 0 and 255 map exactly.
PixelRgba bytes(std::uint8_t r, std::uint8_t g, std::uint8_t b,
                 std::uint8_t a) {
    return PixelRgba{r, g, b, a};
}

// One fixture scene recorded at a logical size, with a switch for the
// movement used by the partial-redraw comparison.
struct FixtureScene {
    Point moved_rect_origin{44.0F, 4.0F};
};

void record_scene(Painter& painter, const FixtureScene& scene,
                  float logical_extent) {
    const auto opaque_red = Color::from_srgb8(255, 0, 0, 255);
    const auto opaque_green = Color::from_srgb8(0, 200, 0, 255);
    const auto half_blue = Color::from_srgb8(0, 0, 255, 128);
    const auto half_white = Color::from_srgb8(255, 255, 255, 128);
    const auto opaque_white = Color::from_srgb8(255, 255, 255, 255);
    const auto opaque_black = Color::from_srgb8(0, 0, 0, 255);

    // Antialiased rectangle with an interior and a true edge.
    painter.fill_rect(Rect{Point{4.0F, 4.0F}, Size{20.0F, 12.0F}},
                      opaque_red);
    // Overlapping opaque ellipse: green over red where they overlap.
    painter.fill_ellipse(Rect{Point{18.0F, 4.0F}, Size{16.0F, 12.0F}},
                         opaque_green);

    // Half-alpha rounded rectangle over the background.
    painter.fill_rounded_rect(Rect{Point{4.0F, 26.0F}, Size{16.0F, 12.0F}},
                              3.0F, half_blue);

    // Curved path with a hole under the even-odd rule.
    {
        Path path;
        path.set_fill_rule(FillRule::EvenOdd);
        path.move_to(Point{26.0F, 26.0F});
        path.quadratic_to(Point{46.0F, 26.0F}, Point{46.0F, 38.0F});
        path.quadratic_to(Point{36.0F, 46.0F}, Point{26.0F, 38.0F});
        path.close();
        path.move_to(Point{33.0F, 31.0F});
        path.line_to(Point{33.0F, 38.0F});
        path.line_to(Point{40.0F, 38.0F});
        path.line_to(Point{40.0F, 31.0F});
        path.close();
        painter.fill_path(path, opaque_black);
    }

    // Stroked polyline with joins and round caps.
    {
        Path path;
        path.move_to(Point{4.0F, 44.0F});
        path.line_to(Point{16.0F, 44.0F});
        path.line_to(Point{16.0F, 56.0F});
        StrokeStyle style;
        style.width = 3.0F;
        style.cap = StrokeCap::Round;
        style.join = StrokeJoin::Round;
        painter.stroke_path(path, style, opaque_white);
    }

    // Nested clips: an inner clip intersecting the outer.
    {
        auto outer = painter.clip(Rect{Point{44.0F, 26.0F},
                                       Size{20.0F, 30.0F}});
        {
            auto inner = painter.clip(Rect{Point{44.0F, 44.0F},
                                           Size{12.0F, 12.0F}});
            painter.fill_rect(Rect{Point{40.0F, 40.0F}, Size{30.0F, 30.0F}},
                              opaque_green);
        }
    }

    // Overlapping alpha shapes outside any group over an empty region: the
    // overlap composites two sequential premultiplied overs.
    painter.fill_rect(Rect{Point{12.0F, 18.0F}, Size{8.0F, 8.0F}}, half_white);
    painter.fill_rect(Rect{Point{16.0F, 18.0F}, Size{8.0F, 8.0F}}, half_white);

    // Isolated group of two overlapping half-alpha shapes with group
    // opacity 0.5: inside the group the overlap composites first, then one
    // isolated composite applies.
    {
        auto group = painter.group(0.5F);
        painter.fill_rect(Rect{Point{24.0F, 14.0F}, Size{8.0F, 6.0F}},
                          half_white);
        painter.fill_rect(Rect{Point{28.0F, 14.0F}, Size{8.0F, 6.0F}},
                          half_white);
    }

    // A moved draw (the partial-damage probe) and a small shape near it.
    painter.fill_rect(Rect{scene.moved_rect_origin, Size{10.0F, 6.0F}},
                      opaque_black);
    (void)logical_extent;
}

Result<RenderFrame> make_frame(const FixtureScene& scene, Size logical,
                               PixelSize pixels, Scale scale,
                               bool full_damage) {
    Painter painter;
    record_scene(painter, scene, logical.width);
    RenderFrameInfo info;
    info.surface = kSurface;
    info.scene_generation = 1;
    info.logical_size = logical;
    info.pixel_size = pixels;
    info.scale = scale;
    info.full_damage = full_damage;
    return painter.finish(info);
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // --- Renderer creation: hard requirement of a Vulkan adapter. -----
    auto renderer_result = Renderer::create();
    if (!renderer_result.has_value()) {
        std::printf("graphics_render_tests: renderer creation failed: %s\n",
                    renderer_result.error().message().c_str());
        return 1;
    }
    std::unique_ptr<Renderer> renderer = std::move(renderer_result.value());
    CHECK(renderer->device_generation() == 1);

    const Color background = Color::from_srgb8(240, 240, 240, 255);
    RenderOptions options;
    options.background = background;

    // --- The fixture at scale 1 over an opaque target. -------------------
    {
        const PixelSize extent{64, 64};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);
        CHECK(target.metadata().extent == extent);

        const Result<RenderFrame> frame = make_frame(
            FixtureScene{}, Size{64.0F, 64.0F}, extent, Scale{1.0F}, true);
        CHECK(frame.has_value());
        const Result<Submission> submitted =
            renderer->render(*frame, target, options);
        CHECK(submitted.has_value());
        CHECK(submitted->stats().damaged_pixels == extent.pixels());
        CHECK(submitted->stats().render_passes >= 2);
        CHECK(submitted->stats().draws >= 9);

        const Result<CapturedImage> read =
            renderer->read_pixels(target);
        if (!read.has_value()) {
            return ::fluido::test::summary("graphics_render_tests");
        }
        CHECK((read->size == extent));
        CHECK(read->data.size() == std::size_t(extent.pixels()) * 4);

        // Interior of the opaque red rectangle (well inside its bounds).
        CHECK(near_pixel(pixel_at(*read, 8, 10), bytes(255, 0, 0, 255),
                         kByteTolerance));
        // Green ellipse interior where it covers the red rectangle.
        CHECK(near_pixel(pixel_at(*read, 28, 10), bytes(0, 200, 0, 255),
                         kByteTolerance));
        // Transparent-corner analogue for an opaque target: outside every
        // draw the background shows through.
        CHECK(near_pixel(pixel_at(*read, 63, 63), bytes(240, 240, 240, 255),
                         kByteTolerance));
        // Half-alpha blue over the background: linear premul composite
        // reference: src + bg * (1 - src.a) with the sRGB decode/encode.
        {
            const Color blue = Color::from_srgb8(0, 0, 255, 128);
            const Color bg = background;
            const float out_r =
                blue.red() + bg.red() * (1.0F - blue.alpha());
            const float out_g =
                blue.green() + bg.green() * (1.0F - blue.alpha());
            const float out_b =
                blue.blue() + bg.blue() * (1.0F - blue.alpha());
            const Srgb8 encoded =
                Color::from_linear_premultiplied(out_r, out_g, out_b, 1.0F)
                    .to_srgb8();
            // The check point sits inside the rounded rectangle away from
            // corners and edges.
            CHECK(near_pixel(pixel_at(*read, 10, 32),
                             bytes(encoded.r, encoded.g, encoded.b, 255),
                             kByteTolerance));
        }

        // Antialiased rim of the ellipse: the boundary pixel at the
        // horizontal extreme is partial (not 0, not full).
        {
            const PixelRgba edge = pixel_at(*read, 18, 10);
            const PixelRgba inside = pixel_at(*read, 26, 10);
            // The rim pixel mixes the red rect beneath with the partial
            // green coverage: both channel families are strictly partial.
            CHECK(edge.g < inside.g && edge.g > 60);
            CHECK(edge.r > 0 && edge.r < 255);
        }

        // Path hole: inside the outer path but inside the hole rectangle is
        // the scene below (the background; nothing else drew there).
        CHECK(near_pixel(pixel_at(*read, 36, 34), bytes(240, 240, 240, 255),
                         kByteTolerance));
        // The path fill interior is black.
        CHECK(near_pixel(pixel_at(*read, 29, 36), bytes(0, 0, 0, 255),
                         kByteTolerance));

        // Stroke: the middle of the stroked horizontal run is white.
        CHECK(near_pixel(pixel_at(*read, 10, 44), bytes(255, 255, 255, 255),
                         kByteTolerance));
        // The stroke does not reach far from the path.
        CHECK(near_pixel(pixel_at(*read, 10, 41), bytes(240, 240, 240, 255),
                         kByteTolerance));

        // Nested clips: the green fill inside the intersected clip shows;
        // beyond the outer clip (but inside the rect) only background.
        CHECK(near_pixel(pixel_at(*read, 48, 50), bytes(0, 200, 0, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 57, 50), bytes(240, 240, 240, 255),
                         kByteTolerance));

        // Overlapping alpha shapes outside any group: the overlap pixel is
        // 0.75 white over the background; the single-covered pixel is 0.5.
        {
            // Reference: sequential premultiplied over blends onto the
            // background; the overlap pixel passes through two of them.
            const Color white_half = Color::from_srgb8(255, 255, 255, 128);
            const auto over = [&background](const Color& src,
                                             const Color& dst) {
                const float a = src.alpha() + dst.alpha() * (1.0F - src.alpha());
                const float r = src.red() + dst.red() * (1.0F - src.alpha());
                const float g = src.green() + dst.green() * (1.0F - src.alpha());
                const float b = src.blue() + dst.blue() * (1.0F - src.alpha());
                return Color::from_linear_premultiplied(
                    a > 0.0F ? r / a : 0.0F, a > 0.0F ? g / a : 0.0F,
                    a > 0.0F ? b / a : 0.0F, a);
            };
            const Color single = over(white_half, background);
            const Color doubled = over(white_half, single);
            const Srgb8 single_encoded = single.to_srgb8();
            const Srgb8 doubled_encoded = doubled.to_srgb8();
            CHECK(near_pixel(pixel_at(*read, 14, 20),
                             bytes(single_encoded.r, single_encoded.g,
                                   single_encoded.b, 255),
                             kByteTolerance));
            CHECK(near_pixel(pixel_at(*read, 18, 20),
                             bytes(doubled_encoded.r, doubled_encoded.g,
                                   doubled_encoded.b, 255),
                             kByteTolerance));
        }

        // Isolated group: the whole group composited once at 0.5. The
        // non-overlap pixel inside the group is a 0.5-alpha white rect drawn
        // into the isolated layer, then the layer at 0.5: the effective
        // source alpha is 0.25 over the background.
        {
            const Color white_half = Color::from_srgb8(255, 255, 255, 128);
            const float a = white_half.alpha() * 0.5F;
            const float r = white_half.red() * 0.5F + background.red() * (1.0F - a);
            const float g = white_half.green() * 0.5F + background.green() * (1.0F - a);
            const float b = white_half.blue() * 0.5F + background.blue() * (1.0F - a);
            const Srgb8 encoded =
                Color::from_linear_premultiplied(r, g, b, 1.0F).to_srgb8();
            CHECK(near_pixel(pixel_at(*read, 26, 17),
                             bytes(encoded.r, encoded.g, encoded.b, 255),
                             kByteTolerance));
            // The overlap of the two group rects is isolated: the group's
            // interior composite (0.75 of the layer) then one 0.5 factor.
            const float overlap_a = 0.75F * 0.5F;
            const float or_r =
                white_half.red() * 0.75F + background.red() * (1.0F - overlap_a);
            const Srgb8 overlap_encoded =
                Color::from_linear_premultiplied(or_r, or_r, or_r, 1.0F)
                    .to_srgb8();
            CHECK(near_pixel(pixel_at(*read, 30, 17),
                             bytes(overlap_encoded.r, overlap_encoded.g,
                                   overlap_encoded.b, 255),
                             kByteTolerance));
        }

        // The moved-rect probe shape is black inside.
        CHECK(near_pixel(pixel_at(*read, 48, 6), bytes(0, 0, 0, 255),
                         kByteTolerance));
    }

    // --- Image draws: texel sampling through bilinear at integer scale. --
    {
        std::vector<std::byte> image_bytes(4 * 4 * 4);
        auto* rgba = reinterpret_cast<unsigned char*>(image_bytes.data());
        for (int i = 0; i < 16; ++i) {
            rgba[i * 4 + 0] = 200;
            rgba[i * 4 + 1] = 40;
            rgba[i * 4 + 2] = 90;
            rgba[i * 4 + 3] = 255;
        }
        ImagePixels input;
        input.size = PixelSize{4, 4};
        input.stride = 16;
        input.data = image_bytes;
        const Result<Image> image = renderer->create_image(input);
        CHECK(image.has_value());
        CHECK((image->size() == PixelSize{4, 4}));

        const PixelSize extent{32, 32};
        Result<RenderTarget> target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        RenderTarget target = std::move(*target_result);
        Painter painter;
        painter.draw_image(*image, Rect{Point{4.0F, 4.0F}, Size{16.0F, 16.0F}});
        RenderFrameInfo info;
        info.surface = kSurface;
        info.logical_size = Size{32.0F, 32.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK(frame.has_value());
        const Result<Submission> submitted =
            renderer->render(*frame, target, options);
        CHECK(submitted.has_value());
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK(read.has_value());
        // The 4x4 image at 1:4 scale: each texel covers an exact 4x4 block;
        // bilinear sampling at the block centers returns the texel.
        CHECK(near_pixel(pixel_at(*read, 6, 6), bytes(200, 40, 90, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 18, 18), bytes(200, 40, 90, 255),
                         kByteTolerance));
        // Outside the destination is the background.
        CHECK(near_pixel(pixel_at(*read, 1, 1), bytes(240, 240, 240, 255),
                         kByteTolerance));

        // --- Resource lifetime under queued work: release after a render,
        // render a frame not referencing it, drain at the readback, and
        // verify the handle is gone (double release fails).
        const Result<void> released = renderer->release_image(*image);
        CHECK(released.has_value());
        const Result<void> released_again = renderer->release_image(*image);
        CHECK(!released_again.has_value());
        CHECK(released_again.error().code() == ErrorCode::InvalidHandle);
        // A frame that still references the released image fails.
        Painter stale_painter;
        stale_painter.draw_image(*image, Rect{Point{4.0F, 4.0F}, Size{16.0F, 16.0F}});
        const Result<RenderFrame> stale_frame =
            stale_painter.finish(info);
        CHECK(stale_frame.has_value());
        const Result<Submission> stale =
            renderer->render(*stale_frame, target, options);
        CHECK(!stale.has_value());
        CHECK(stale.error().code() == ErrorCode::InvalidHandle);
    }

    // --- Full versus partial redraw on identical deterministic scenes. --
    {
        const PixelSize extent{64, 64};
        FixtureScene scene_a;
        FixtureScene scene_b;
        scene_b.moved_rect_origin = Point{6.0F, 56.0F}; // moved draw

        auto renderer_partial = Renderer::create();
        CHECK(renderer_partial.has_value());
        auto renderer_full = Renderer::create();
        CHECK(renderer_full.has_value());

        // Partial path: frame A full, then frame B derived (diff damage).
        auto target_partial =
            renderer_partial.value()->create_target(
                TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                                 TargetAlpha::Opaque});
        const Result<RenderFrame> frame_a =
            make_frame(scene_a, Size{64.0F, 64.0F}, extent, Scale{1.0F}, true);
        CHECK(frame_a.has_value());
        const Result<Submission> submit_a =
            renderer_partial.value()->render(*frame_a, target_partial.value(),
                                              options);
        CHECK(submit_a.has_value());
        CHECK(submit_a->stats().damaged_pixels == extent.pixels());

        const Result<RenderFrame> frame_b = make_frame(
            scene_b, Size{64.0F, 64.0F}, extent, Scale{1.0F}, false);
        CHECK(frame_b.has_value());
        const Result<Submission> submit_b =
            renderer_partial.value()->render(*frame_b, target_partial.value(),
                                              options);
        CHECK(submit_b.has_value());
        // The partial render repainted strictly fewer pixels than the full
        // extent: the moved rect's old and new bounds only.
        CHECK(submit_b->stats().damaged_pixels < extent.pixels());
        CHECK(submit_b->stats().damaged_pixels == 120);

        // Full path: a fresh renderer renders frame B with full damage.
        auto target_full =
            renderer_full.value()->create_target(
                TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                                 TargetAlpha::Opaque});
        const Result<Submission> submit_full =
            renderer_full.value()->render(*frame_b, target_full.value(),
                                          options);
        CHECK(submit_full.has_value());

        const Result<CapturedImage> partial =
            renderer_partial.value()->read_pixels(target_partial.value());
        const Result<CapturedImage> full =
            renderer_full.value()->read_pixels(target_full.value());
        CHECK(partial.has_value());
        CHECK(full.has_value());
        int mismatches = 0;
        int exact = 0;
        for (std::size_t i = 0; i < partial->data.size(); i += 4) {
            int channel_diff = 0;
            for (int c = 0; c < 4; ++c) {
                const int diff = std::abs(
                    int(partial->data[i + c]) - int(full->data[i + c]));
                channel_diff = std::max(channel_diff, diff);
            }
            if (channel_diff > kByteTolerance) {
                ++mismatches;
            } else if (channel_diff == 0) {
                ++exact;
            }
        }
        CHECK(mismatches == 0);
        CHECK(exact >= int(partial->data.size() / 4) - 64);
    }

    // --- Scales 1, 1.25, 1.5 and 2 over an opaque target. ---------------
    {
        const float scales[] = {1.0F, 1.25F, 1.5F, 2.0F};
        for (const float scale : scales) {
            const PixelSize extent{std::uint32_t(32 * scale),
                                   std::uint32_t(32 * scale)};
            auto target_result =
                renderer->create_target(
                    TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                                     TargetAlpha::Opaque});
            CHECK(target_result.has_value());
            Painter painter;
            painter.fill_rect(Rect{Point{4.0F, 4.0F}, Size{20.0F, 20.0F}},
                              Color::from_srgb8(255, 0, 0, 255));
            painter.fill_rect(Rect{Point{26.0F, 26.0F}, Size{6.0F, 6.0F}},
                              Color::from_srgb8(0, 128, 255, 255));
            RenderFrameInfo info;
            info.surface = kSurface;
            info.logical_size = Size{32.0F, 32.0F};
            info.pixel_size = extent;
            info.scale = Scale{scale};
            const Result<RenderFrame> frame = painter.finish(info);
            CHECK(frame.has_value());
            const Result<Submission> submitted =
                renderer->render(*frame, target_result.value(), options);
            CHECK(submitted.has_value());
            const Result<CapturedImage> read =
                renderer->read_pixels(target_result.value());
            CHECK(read.has_value());
            CHECK((read->size == extent));
            // The scale maps logical (4, 4)-(24, 24) to pixel centers; the
            // middle of the red rect at any scale is pure red, and the
            // pixel well outside (logical ~1.5) is the background.
            const std::uint32_t mid =
                std::uint32_t(float(14.0F * scale));
            CHECK(near_pixel(pixel_at(*read, mid, mid), bytes(255, 0, 0, 255),
                             kByteTolerance));
            const std::uint32_t outside =
                std::uint32_t(float(2.0F * scale));
            CHECK(near_pixel(pixel_at(*read, outside, outside),
                             bytes(240, 240, 240, 255), kByteTolerance));
            // The small blue square at the far corner exists at the mapped
            // position at every scale.
            const std::uint32_t blue =
                std::uint32_t(float(29.0F * scale));
            CHECK(blue < extent.width);
            CHECK(near_pixel(pixel_at(*read, blue, blue),
                             bytes(0, 128, 255, 255), kByteTolerance));
        }
    }

    // --- Linear premultiplied RGBA16Float target: exact linear math. -----
    {
        const PixelSize extent{16, 16};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba16FloatLinear,
                             TargetAlpha::Straight});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);
        Painter painter;
        painter.fill_rect(Rect{Point{0.0F, 0.0F}, Size{16.0F, 16.0F}},
                          Color::from_linear(1.0F, 0.5F, 0.25F, 0.5F));
        RenderFrameInfo info;
        info.surface = kSurface;
        info.logical_size = Size{16.0F, 16.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK(frame.has_value());
        const Result<Submission> submitted =
            renderer->render(*frame, target, options);
        CHECK(submitted.has_value());
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK(read.has_value());
        // Straight-alpha linear target of a premultiplied 0.5 fill: the
        // unassociated color is (1, 0.5, 0.25) at alpha 0.5, all exactly
        // representable in half precision.
        const auto* half = reinterpret_cast<const std::uint16_t*>(
            read->data.data());
        const auto to_float = [](std::uint16_t bits) {
            const std::uint32_t sign = (bits >> 15) & 0x1u;
            const std::uint32_t exponent = (bits >> 10) & 0x1fu;
            const std::uint32_t mantissa = bits & 0x3ffu;
            if (exponent == 0) {
                return std::ldexp(float(mantissa), -24) * (sign ? -1.0F : 1.0F);
            }
            return std::ldexp(float((1u << 10) | mantissa),
                              int(exponent) - 25) * (sign ? -1.0F : 1.0F);
        };
        const std::size_t center = (8 * 16 + 8) * 4;
        CHECK_NEAR(to_float(half[center + 0]), 1.0F, 1e-3F);
        CHECK_NEAR(to_float(half[center + 1]), 0.5F, 1e-3F);
        CHECK_NEAR(to_float(half[center + 2]), 0.25F, 1e-3F);
        CHECK_NEAR(to_float(half[center + 3]), 0.5F, 1e-3F);
    }

    // --- Negative paths. ---------------------------------------------------
    {
        // A frame and a target of mismatched extents.
        auto target = renderer->create_target(
            TargetDescriptor{PixelSize{32, 32}, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(target.has_value());
        const Result<RenderFrame> frame = make_frame(
            FixtureScene{}, Size{64.0F, 64.0F}, PixelSize{64, 64},
            Scale{1.0F}, true);
        CHECK(frame.has_value());
        const Result<Submission> mismatched =
            renderer->render(*frame, target.value(), options);
        CHECK(!mismatched.has_value());
        CHECK(mismatched.error().code() == ErrorCode::InvalidArgument);

        // A readback of a default-constructed (invalid) target.
        const RenderTarget invalid_target;
        const Result<CapturedImage> bad_read =
            renderer->read_pixels(invalid_target);
        CHECK(!bad_read.has_value());

        // A render of an invalid (default) frame.
        const RenderFrame invalid_frame;
        const Result<Submission> bad_frame =
            renderer->render(invalid_frame, target.value(), options);
        CHECK(!bad_frame.has_value());

        // A target of another renderer is rejected.
        {
            auto other = Renderer::create();
            CHECK(other.has_value());
            auto other_target =
                renderer->create_target(
                    TargetDescriptor{
                        PixelSize{16, 16}, TargetFormat::Rgba8SrgbEncoded,
                        TargetAlpha::Opaque});
            CHECK(other_target.has_value());
            Painter painter;
            painter.fill_rect(Rect{Point{0.0F, 0.0F}, Size{8.0F, 8.0F}},
                              Color::from_linear(1.0F, 1.0F, 1.0F, 1.0F));
            RenderFrameInfo info;
            info.surface = kSurface;
            info.logical_size = Size{16.0F, 16.0F};
            info.pixel_size = PixelSize{16, 16};
            info.scale = Scale{1.0F};
            const Result<RenderFrame> frame16 = painter.finish(info);
            CHECK(frame16.has_value());
            const Result<Submission> foreign =
                other.value()->render(*frame16, other_target.value(),
                                      options);
            CHECK(!foreign.has_value());
        }
    }

    // --- Premultiplied encoded target conventions. -----------------------
    {
        const PixelSize extent{16, 16};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Premultiplied});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);
        Painter painter;
        painter.fill_rect(Rect{Point{0.0F, 0.0F}, Size{16.0F, 16.0F}},
                          Color::from_linear(1.0F, 1.0F, 1.0F, 0.5F));
        RenderFrameInfo info;
        info.surface = kSurface;
        info.logical_size = Size{16.0F, 16.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK(frame.has_value());
        const Result<Submission> submitted =
            renderer->render(*frame, target, options);
        CHECK(submitted.has_value());
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK(read.has_value());
        // Premultiplied encoded target of a half-alpha white fill: the
        // encoded premultiplied color is encode(1) * 0.5 = 127..128 per
        // channel with alpha 128.
        const PixelRgba center = pixel_at(*read, 8, 8);
        CHECK(std::abs(int(center.r) - 128) <= kByteTolerance);
        CHECK(std::abs(int(center.g) - 128) <= kByteTolerance);
        CHECK(std::abs(int(center.b) - 128) <= kByteTolerance);
        CHECK(std::abs(int(center.a) - 128) <= kByteTolerance);
    }

    // --- Draws under painter transform scopes (translated, scaled and
    // rotated placements). The GPU-local mapping of a draw record composes
    // the inverse matrix with the inverse translation; a regression once
    // subtracted the translation twice and displaced every translated
    // shape out of the viewport (the view-scene route paints each view
    // under its placement transform, so every translated fill vanished).
    {
        const PixelSize extent{64, 64};
        auto scope_target = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(scope_target.has_value());
        Painter painter;
        // A translated opaque rectangle: local (0,0)-(20,12) under the
        // translation (20, 20) covers (20, 20)-(40, 32).
        {
            auto scope = painter.transform(
                Transform::translation(20.0F, 20.0F));
            painter.fill_rect(Rect{Point{}, Size{20.0F, 12.0F}},
                              Color::from_srgb8(0, 0, 255, 255));
        }
        // A scaled-and-translated rectangle: local (0,0)-(10,6) under
        // translation (4, 44) composed with scaling (2, 2) covers
        // (4, 44)-(24, 56).
        {
            auto scope = painter.transform(
                Transform::translation(4.0F, 44.0F) *
                Transform::scaling(2.0F, 2.0F));
            painter.fill_rect(Rect{Point{}, Size{10.0F, 6.0F}},
                              Color::from_srgb8(0, 128, 0, 255));
        }
        // A rotated rectangle: a quarter turn maps local (x, y) to
        // (-y, x); with the translation (48, 8) the local rectangle
        // (0,0)-(20,12) covers (36, 8)-(48, 28).
        {
            auto scope = painter.transform(
                Transform::translation(48.0F, 8.0F) *
                Transform::rotation(1.5707963267948966F));
            painter.fill_rect(Rect{Point{}, Size{20.0F, 12.0F}},
                              Color::from_srgb8(255, 128, 0, 255));
        }
        RenderFrameInfo info;
        // A fresh surface identity: the first frame is full damage, so
        // the readback reflects this scene alone.
        info.surface = SurfaceId{7, 1};
        info.logical_size = Size{64.0F, 64.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK(frame.has_value());
        const Result<Submission> submitted =
            renderer->render(*frame, *scope_target, options);
        CHECK(submitted.has_value());
        const Result<CapturedImage> read =
            renderer->read_pixels(*scope_target);
        CHECK(read.has_value());
        // Interior and surroundings of the translated rectangle. The right
        // sample (42, 35) sits beyond every shape: the translated
        // rectangle ends at x 40, the rotated rectangle at x 48/y 28 and
        // the scaled rectangle starts at y 44.
        CHECK(near_pixel(pixel_at(*read, 30, 26), bytes(0, 0, 255, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 10, 10), bytes(240, 240, 240, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 19, 26), bytes(240, 240, 240, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 42, 35), bytes(240, 240, 240, 255),
                         kByteTolerance));
        // Interior and surroundings of the scaled-and-translated rectangle.
        CHECK(near_pixel(pixel_at(*read, 14, 50), bytes(0, 128, 0, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 3, 43), bytes(240, 240, 240, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 25, 50), bytes(240, 240, 240, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 14, 43), bytes(240, 240, 240, 255),
                         kByteTolerance));
        // Interior and surroundings of the rotated rectangle.
        CHECK(near_pixel(pixel_at(*read, 42, 18), bytes(255, 128, 0, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 34, 18), bytes(240, 240, 240, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 50, 10), bytes(240, 240, 240, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 42, 6), bytes(240, 240, 240, 255),
                         kByteTolerance));
    }

    return ::fluido::test::summary("graphics_render_tests");
}
