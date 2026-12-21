// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 3 GPU material laboratory (IMPLEMENTATION.txt 9.4 against
// DESIGN.txt 13.1): frost and glass over uniform pale/dark backdrops and
// a stepped gradient, constant-color preservation under the blur chain,
// bounded blur reach (content outside the capture region cannot appear),
// missing-backdrop fallback on a transparent target, ordered overlapping
// materials, grouped-shape merging within the merge distance, the
// elevation shadow of a shadow-carrying solid, full-versus-partial damage
// agreement with materials in the scene, the scales 1/1.25/1.5/2, the
// appearance-reduced-transparency solid form, and the debug luminance
// statistics. The fixture requires a working Vulkan adapter; a missing
// device is a failure, never a silent skip.

#include "test_harness.hpp"

#include <cmath>
#include <cstring>
#include <vector>

#include <fluido/appearance/appearance.hpp>
#include <fluido/foundation/color.hpp>
#include <fluido/graphics/painter.hpp>
#include <fluido/graphics/renderer.hpp>

using namespace fluido;

namespace {

const SurfaceId kSurface{1, 1};
constexpr int kByteTolerance = 1;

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

bool same_pixel(const PixelRgba& a, const PixelRgba& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

bool near_pixel(const PixelRgba& got, const PixelRgba& want, int tolerance) {
    return std::abs(int(got.r) - int(want.r)) <= tolerance &&
           std::abs(int(got.g) - int(want.g)) <= tolerance &&
           std::abs(int(got.b) - int(want.b)) <= tolerance &&
           std::abs(int(got.a) - int(want.a)) <= tolerance;
}

PixelRgba bytes(std::uint8_t r, std::uint8_t g, std::uint8_t b,
                std::uint8_t a) {
    return PixelRgba{r, g, b, a};
}

// The mix of two encoded colors in linear light, encoded back (the tint
// mix of the material shader).
PixelRgba linear_mix(std::uint8_t r0, std::uint8_t g0, std::uint8_t b0,
                     std::uint8_t r1, std::uint8_t g1, std::uint8_t b1,
                     float weight) {
    const Color backdrop = Color::from_srgb8(r0, g0, b0, 255);
    const Color tint = Color::from_srgb8(r1, g1, b1, 255);
    const Srgb8 mixed = Color::from_linear_premultiplied(
                            backdrop.red() + (tint.red() - backdrop.red()) * weight,
                            backdrop.green() + (tint.green() - backdrop.green()) * weight,
                            backdrop.blue() + (tint.blue() - backdrop.blue()) * weight,
                            1.0F)
                            .to_srgb8();
    return bytes(mixed.r, mixed.g, mixed.b, 255);
}

// Prints the diagnostic of a failed Result and reports the check; the
// early return keeps a failed render from cascading into further GPU work.
#define CHECK_RESULT(expr, label)                                        \
    do {                                                                 \
        auto&& _r = (expr);                                              \
        if (!_r.has_value()) {                                           \
            std::printf("material_render_tests: %s failed: %s\n",       \
                        label, _r.error().message().c_str());            \
        }                                                                \
        CHECK(_r.has_value());                                           \
        if (!_r.has_value()) {                                           \
            return ::fluido::test::summary("material_render_tests");     \
        }                                                                \
    } while (false)

GlassMaterial functional_glass() {
    // The GlassFunctional commissioning parameters of DESIGN.txt 7.3
    // resolved from the light appearance at the default strength.
    const AppearanceSnapshot snapshot =
        AppearanceSnapshot::resolve(AppearancePreferences{}, 1);
    const Material material = snapshot.glass_functional();
    return material.glass();
}

FrostMaterial panel_frost(const AppearanceSnapshot& snapshot) {
    const Material material = snapshot.frost_panel();
    return material.frost();
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    auto renderer_result = Renderer::create();
    if (!renderer_result.has_value()) {
        std::printf("material_render_tests: renderer creation failed: %s\n",
                    renderer_result.error().message().c_str());
        return 1;
    }
    std::unique_ptr<Renderer> renderer = std::move(renderer_result.value());

    const AppearanceSnapshot light =
        AppearanceSnapshot::resolve(AppearancePreferences{}, 1);
    const Color background = Color::from_srgb8(240, 240, 240, 255);
    RenderOptions options;
    options.background = background;

    // --- Frost constant-color preservation over an opaque backdrop. ----
    {
        std::printf("case: frost-constant\n");
        const PixelSize extent{96, 96};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK_RESULT(target_result, "frost case target");
        RenderTarget target = std::move(*target_result);

        Painter painter;
        // A uniform red backdrop over the whole target: the blur chain of
        // a constant input preserves the constant exactly.
        painter.fill_rect(Rect{Point{}, Size{96.0F, 96.0F}},
                          Color::from_srgb8(255, 0, 0, 255));
        const FrostMaterial frost = panel_frost(light);
        painter.draw_material(
            Shape::rounded_rect(Rect{Point{8.0F, 8.0F}, Size{28.0F, 28.0F}},
                                 10.0F),
            Material::frost(frost));
        RenderFrameInfo info;
        info.surface = kSurface;
        info.logical_size = Size{96.0F, 96.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK_RESULT(frame, "frost case frame");
        const Result<Submission> submitted =
            renderer->render(*frame, target, options);
        CHECK_RESULT(submitted, "frost case render");
        CHECK(submitted->stats().render_passes >= 3);
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK_RESULT(read, "frost case readback");

        // Interior of the frost: mix(red backdrop, raised-content tint,
        // 0.76) in linear light (DESIGN.txt 7.3 baseline).
        const Srgb8 tint = light.colors().raised_content.to_srgb8();
        const PixelRgba expected = linear_mix(255, 0, 0, tint.r, tint.g,
                                              tint.b, frost.tint_weight);
        const PixelRgba got_frost = pixel_at(*read, 22, 22);
        if (!near_pixel(got_frost, expected, kByteTolerance)) {
            std::printf("frost interior got %u,%u,%u,%u want %u,%u,%u,%u\n",
                        got_frost.r, got_frost.g, got_frost.b, got_frost.a,
                        expected.r, expected.g, expected.b, expected.a);
        }
        CHECK(near_pixel(got_frost, expected, kByteTolerance));
        // Outside the material region: the red backdrop unchanged.
        CHECK(near_pixel(pixel_at(*read, 80, 80), bytes(255, 0, 0, 255),
                         kByteTolerance));
    }

    // --- A frost under a painter transform scope (translated material). -
    // The material pass maps each shape record into its local space with
    // the inverse transform; a regression once subtracted the inverse
    // translation twice, displacing every translated material (a panel in
    // a laid-out view tree) out of the viewport.
    {
        std::printf("case: frost-translated\n");
        const PixelSize extent{96, 96};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK_RESULT(target_result, "translated frost target");
        RenderTarget target = std::move(*target_result);

        Painter painter;
        // A uniform red backdrop over the whole target.
        painter.fill_rect(Rect{Point{}, Size{96.0F, 96.0F}},
                          Color::from_srgb8(255, 0, 0, 255));
        const FrostMaterial frost = panel_frost(light);
        {
            auto scope = painter.transform(
                Transform::translation(40.0F, 40.0F));
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{}, Size{28.0F, 28.0F}},
                                    10.0F),
                Material::frost(frost));
        }
        RenderFrameInfo info;
        // A fresh surface identity: the first frame is full damage.
        info.surface = SurfaceId{3, 1};
        info.logical_size = Size{96.0F, 96.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK_RESULT(frame, "translated frost frame");
        CHECK_RESULT(renderer->render(*frame, target, options),
                     "translated frost render");
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK_RESULT(read, "translated frost readback");

        // Interior of the translated frost: the same tint mix over the
        // uniform backdrop, at the translated position.
        const Srgb8 tint = light.colors().raised_content.to_srgb8();
        const PixelRgba expected = linear_mix(255, 0, 0, tint.r, tint.g,
                                              tint.b, frost.tint_weight);
        const PixelRgba got = pixel_at(*read, 54, 54);
        if (!near_pixel(got, expected, kByteTolerance)) {
            std::printf("translated frost interior got %u,%u,%u,%u want "
                        "%u,%u,%u,%u\n",
                        got.r, got.g, got.b, got.a, expected.r, expected.g,
                        expected.b, expected.a);
        }
        CHECK(near_pixel(got, expected, kByteTolerance));
        // The untranslated interior region stays the bare backdrop.
        CHECK(near_pixel(pixel_at(*read, 20, 20), bytes(255, 0, 0, 255),
                         kByteTolerance));
        CHECK(near_pixel(pixel_at(*read, 80, 80), bytes(255, 0, 0, 255),
                         kByteTolerance));
    }

    // --- The optical glass over a uniform backdrop: interior and rims. --
    {
        std::printf("case: glass-rims\n");
        const PixelSize extent{96, 96};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);

        Painter painter;
        painter.fill_rect(Rect{Point{}, Size{96.0F, 96.0F}},
                          Color::from_srgb8(128, 128, 128, 255));
        const GlassMaterial glass = functional_glass();
        painter.draw_material(
            Shape::rounded_rect(Rect{Point{12.0F, 12.0F}, Size{40.0F, 40.0F}},
                                16.0F),
            Material::glass(glass));
        RenderFrameInfo info;
        info.surface = kSurface;
        info.logical_size = Size{96.0F, 96.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK_RESULT(frame, "glass case frame");
        CHECK_RESULT(renderer->render(*frame, target, options),
                     "glass case render");
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK_RESULT(read, "glass case readback");

        // Interior (deep inside the optical band): the plain glass tint
        // mix of the uniform backdrop.
        const Srgb8 tint = light.colors().raised_content.to_srgb8();
        const PixelRgba expected = linear_mix(128, 128, 128, tint.r, tint.g,
                                              tint.b, glass.frost.tint_weight);
        CHECK(near_pixel(pixel_at(*read, 32, 32), expected, 2));
        const PixelRgba interior = pixel_at(*read, 32, 32);
        // The rims respond along the fixed scene-light direction: the
        // top-edge midpoint (nearly facing the light) is lighter than the
        // interior; the bottom-edge midpoint (facing away) is darker.
        CHECK(pixel_at(*read, 32, 13).r > interior.r);
        CHECK(pixel_at(*read, 32, 51).r < interior.r);
        // The backdrop stays visible through the tint: the interior
        // differs from the bare backdrop.
        CHECK(interior.r != 128);
    }

    // --- Bounded blur reach: content outside the capture region cannot
    // appear; content within the reach does affect the material. ---------
    {
        const PixelSize extent{96, 96};
        int marker_surface = 20;
        const auto render_with_marker = [&](int marker_x) {
            auto target_result = renderer->create_target(
                TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                                 TargetAlpha::Opaque});
            Painter painter;
            // A neutral backdrop and a black vertical marker strip.
            painter.fill_rect(Rect{Point{}, Size{96.0F, 96.0F}},
                              Color::from_srgb8(200, 200, 200, 255));
            painter.fill_rect(
                Rect{Point{float(marker_x), 8.0F}, Size{2.0F, 80.0F}},
                Color::from_srgb8(0, 0, 0, 255));
            const FrostMaterial frost = panel_frost(light);
            // The frost region [8..32]: the effect reach (3 sigma = 27)
            // puts the capture region at [0..59].
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{8.0F, 8.0F}, Size{24.0F, 24.0F}},
                                    8.0F),
                Material::frost(frost));
            RenderFrameInfo info;
            // A fresh surface identity per render isolates the
            // persistent-scene interplay while the defect is localized.
            info.surface = SurfaceId{std::uint32_t(++marker_surface), 1};
            info.logical_size = Size{96.0F, 96.0F};
            info.pixel_size = extent;
            info.scale = Scale{1.0F};
            const Result<RenderFrame> frame = painter.finish(info);
            Result<Submission> submitted =
                renderer->render(*frame, *target_result, options);
            if (!submitted.has_value()) {
                std::printf("material_render_tests: reach case render "
                            "failed: %s\n",
                            submitted.error().message().c_str());
            }
            CHECK(submitted.has_value());
            Result<CapturedImage> read =
                renderer->read_pixels(*target_result);
            if (!read.has_value()) {
                std::printf("material_render_tests: reach case readback "
                            "failed: %s\n",
                            read.error().message().c_str());
            }
            CHECK(read.has_value());
            return read;
        };
        const Result<CapturedImage> far_marker = render_with_marker(70);
        const Result<CapturedImage> near_marker = render_with_marker(52);
        // The FrostPanel recipe's effect reach is the shadow support
        // (3*10 + 5 = 35), so the capture region is [8-35 .. 32+35] =
        // [0..67]: a marker beyond 67 cannot be captured. Two renders with
        // markers beyond the region produce identical frost pixels.
        const Result<CapturedImage> farther = render_with_marker(80);
        for (std::uint32_t y = 12; y < 28; ++y) {
            for (std::uint32_t x = 8; x < 32; ++x) {
                CHECK(same_pixel(pixel_at(*far_marker, x, y),
                                 pixel_at(*farther, x, y)));
            }
        }
        // The printed rows record the actual diffusion of the chain
        // (DESIGN.txt 13.1: measure the resulting diffusion in pixels) and
        // the control scene without the material.
        std::printf("marker rows y=20 far:");
        for (std::uint32_t x = 0; x < 96; ++x) {
            std::printf(" %u", pixel_at(*far_marker, x, 20).r);
        }
        std::printf("\nmarker rows y=20 near:");
        for (std::uint32_t x = 0; x < 96; ++x) {
            std::printf(" %u", pixel_at(*near_marker, x, 20).r);
        }
        std::printf("\n");
        {
            // Control: the same scene without the frost material.
            auto target_result = renderer->create_target(
                TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                                 TargetAlpha::Opaque});
            Painter painter;
            painter.fill_rect(Rect{Point{}, Size{96.0F, 96.0F}},
                              Color::from_srgb8(200, 200, 200, 255));
            painter.fill_rect(Rect{Point{40.0F, 8.0F}, Size{2.0F, 80.0F}},
                              Color::from_srgb8(0, 0, 0, 255));
            RenderFrameInfo info;
            info.surface = kSurface;
            info.logical_size = Size{96.0F, 96.0F};
            info.pixel_size = extent;
            info.scale = Scale{1.0F};
            const Result<RenderFrame> frame = painter.finish(info);
            CHECK(frame.has_value());
            CHECK(renderer->render(*frame, *target_result, options)
                      .has_value());
            Result<CapturedImage> read =
                renderer->read_pixels(*target_result);
            CHECK(read.has_value());
            if (read.has_value()) {
                std::printf("marker rows y=20 control:");
                for (std::uint32_t x = 0; x < 96; ++x) {
                    std::printf(" %u", pixel_at(*read, x, 20).r);
                }
                std::printf("\n");
            }
        }
        // Bisect the shift: a no-blur frost (level count 0) and a
        // shadow-carrying solid render the same marker to see whether the
        // displacement follows the material route's record count.
        const auto render_variant = [&](const Material& material) {
            auto target_result = renderer->create_target(
                TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                                 TargetAlpha::Opaque});
            Painter painter;
            painter.fill_rect(Rect{Point{}, Size{96.0F, 96.0F}},
                              Color::from_srgb8(200, 200, 200, 255));
            painter.fill_rect(Rect{Point{40.0F, 8.0F}, Size{2.0F, 80.0F}},
                              Color::from_srgb8(0, 0, 0, 255));
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{8.0F, 8.0F}, Size{24.0F, 24.0F}},
                                    8.0F),
                material);
            RenderFrameInfo info;
            info.surface = SurfaceId{std::uint32_t(++marker_surface), 1};
            info.logical_size = Size{96.0F, 96.0F};
            info.pixel_size = extent;
            info.scale = Scale{1.0F};
            const Result<RenderFrame> frame = painter.finish(info);
            CHECK(frame.has_value());
            CHECK(renderer->render(*frame, *target_result, options)
                      .has_value());
            Result<CapturedImage> read = renderer->read_pixels(*target_result);
            CHECK(read.has_value());
            if (read.has_value()) {
                std::printf("variant row:");
                for (std::uint32_t x = 0; x < 96; ++x) {
                    std::printf(" %u", pixel_at(*read, x, 20).r);
                }
                std::printf("\n");
            }
        };
        {
            FrostMaterial no_blur = panel_frost(light);
            no_blur.blur_sigma = 0.5F;
            render_variant(Material::frost(no_blur));
        }
        {
            FrostMaterial small_blur = panel_frost(light);
            small_blur.blur_sigma = 2.0F;
            render_variant(Material::frost(small_blur));
        }
        {
            render_variant(light.material_for(SurfaceRole::RaisedContent));
        }
        // Order probe: the full frost with the marker drawn AFTER the
        // material instead of before it.
        {
            auto target_result = renderer->create_target(
                TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                                 TargetAlpha::Opaque});
            Painter painter;
            painter.fill_rect(Rect{Point{}, Size{96.0F, 96.0F}},
                              Color::from_srgb8(200, 200, 200, 255));
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{8.0F, 8.0F}, Size{24.0F, 24.0F}},
                                    8.0F),
                Material::frost(panel_frost(light)));
            painter.fill_rect(Rect{Point{40.0F, 8.0F}, Size{2.0F, 80.0F}},
                              Color::from_srgb8(0, 0, 0, 255));
            RenderFrameInfo info;
            info.surface = SurfaceId{std::uint32_t(++marker_surface), 1};
            info.logical_size = Size{96.0F, 96.0F};
            info.pixel_size = extent;
            info.scale = Scale{1.0F};
            const Result<RenderFrame> frame = painter.finish(info);
            CHECK(frame.has_value());
            CHECK(renderer->render(*frame, *target_result, options)
                      .has_value());
            Result<CapturedImage> read = renderer->read_pixels(*target_result);
            CHECK(read.has_value());
            if (read.has_value()) {
                std::printf("after-frost marker row:");
                for (std::uint32_t x = 0; x < 96; ++x) {
                    std::printf(" %u", pixel_at(*read, x, 20).r);
                }
                std::printf("\n");
            }
        }
        // Fresh-renderer probe: the identical full-frost scene on a new
        // renderer's very first render.
        {
            auto fresh_result = Renderer::create();
            CHECK(fresh_result.has_value());
            std::unique_ptr<Renderer> fresh = std::move(fresh_result.value());
            auto target_result = fresh->create_target(
                TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                                 TargetAlpha::Opaque});
            Painter painter;
            painter.fill_rect(Rect{Point{}, Size{96.0F, 96.0F}},
                              Color::from_srgb8(200, 200, 200, 255));
            painter.fill_rect(Rect{Point{40.0F, 8.0F}, Size{2.0F, 80.0F}},
                              Color::from_srgb8(0, 0, 0, 255));
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{8.0F, 8.0F}, Size{24.0F, 24.0F}},
                                    8.0F),
                Material::frost(panel_frost(light)));
            RenderFrameInfo info;
            info.surface = SurfaceId{30, 1};
            info.logical_size = Size{96.0F, 96.0F};
            info.pixel_size = extent;
            info.scale = Scale{1.0F};
            const Result<RenderFrame> frame = painter.finish(info);
            CHECK(frame.has_value());
            CHECK(fresh->render(*frame, *target_result, options).has_value());
            Result<CapturedImage> read = fresh->read_pixels(*target_result);
            CHECK(read.has_value());
            if (read.has_value()) {
                std::printf("fresh-renderer marker row:");
                for (std::uint32_t x = 0; x < 96; ++x) {
                    std::printf(" %u", pixel_at(*read, x, 20).r);
                }
                std::printf("\n");
            }
        }

        CHECK(pixel_at(*near_marker, 30, 20).r <
              pixel_at(*far_marker, 30, 20).r);
    }

    // --- Missing backdrop on a transparent target: the tint fallback. --
    {
        std::printf("case: fallback\n");
        const PixelSize extent{64, 64};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Premultiplied});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);

        Painter painter;
        const FrostMaterial frost = panel_frost(light);
        painter.draw_material(
            Shape::rounded_rect(Rect{Point{8.0F, 8.0F}, Size{24.0F, 24.0F}},
                                 8.0F),
            Material::frost(frost));
        RenderFrameInfo info;
        info.surface = kSurface;
        info.logical_size = Size{64.0F, 64.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK_RESULT(frame, "fallback case frame");
        CHECK_RESULT(renderer->render(*frame, target, options),
                     "fallback case render");
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK_RESULT(read, "fallback case readback");

        // No scene content behind: the frost provides its own tint color
        // at the tint weight (the honest fallback of DESIGN.txt 7.2). The
        // target is premultiplied-encoded: the bytes are the encoded tint
        // reassociated by the alpha (rgb = encode(tint) * w, a = w).
        const Srgb8 tint = light.colors().raised_content.to_srgb8();
        const float weight = frost.tint_weight;
        const Srgb8 encoded{
            std::uint8_t(double(tint.r) * weight + 0.5),
            std::uint8_t(double(tint.g) * weight + 0.5),
            std::uint8_t(double(tint.b) * weight + 0.5),
            std::uint8_t(255.0 * weight + 0.5),
        };
        const PixelRgba got_fallback = pixel_at(*read, 20, 20);
        if (!near_pixel(got_fallback,
                        bytes(encoded.r, encoded.g, encoded.b, encoded.a),
                        2)) {
            std::printf("fallback interior got %u,%u,%u,%u want %u,%u,%u,%u"
                        "\n",
                        got_fallback.r, got_fallback.g, got_fallback.b,
                        got_fallback.a, encoded.r, encoded.g, encoded.b,
                        encoded.a);
        }
        CHECK(near_pixel(got_fallback,
                         bytes(encoded.r, encoded.g, encoded.b, encoded.a),
                         2));
        // Outside the shape: fully transparent.
        CHECK(near_pixel(pixel_at(*read, 60, 60), bytes(0, 0, 0, 0),
                         kByteTolerance));
    }

    // --- Ordered materials: a later glass samples the composited scene
    // including the earlier glass. ---------------------------------------
    {
        std::printf("case: ordered\n");
        const PixelSize extent{96, 96};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);

        Painter painter;
        painter.fill_rect(Rect{Point{}, Size{96.0F, 96.0F}},
                          Color::from_srgb8(255, 0, 0, 255));
        const GlassMaterial glass = functional_glass();
        // Lower glass first...
        painter.draw_material(
            Shape::rounded_rect(Rect{Point{8.0F, 8.0F}, Size{40.0F, 40.0F}},
                                 10.0F),
            Material::glass(glass));
        // ...then a content band over both, then the upper glass over it.
        painter.fill_rect(Rect{Point{30.0F, 0.0F}, Size{6.0F, 96.0F}},
                          Color::from_srgb8(0, 0, 255, 255));
        painter.draw_material(
            Shape::rounded_rect(Rect{Point{40.0F, 30.0F}, Size{36.0F, 36.0F}},
                                 12.0F),
            Material::glass(glass));
        RenderFrameInfo info;
        info.surface = kSurface;
        info.logical_size = Size{96.0F, 96.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK(frame.has_value());
        CHECK(renderer->render(*frame, target, options).has_value());
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK(read.has_value());

        // The upper glass interior mixes the composed backdrop: the blue
        // band plus red field, dominated by the tint. It differs from the
        // same glass drawn over the plain red field and from the bare
        // field: the ordering is exercised by construction.
        CHECK(!same_pixel(pixel_at(*read, 58, 48), pixel_at(*read, 90, 90)));
        // And it is a tinted value, not raw backdrop.
        CHECK(pixel_at(*read, 58, 48).r < 255);
    }

    // --- Grouped shapes merge within the merge distance. ----------------
    {
        std::printf("case: group\n");
        const PixelSize extent{96, 96};
        const auto render = [&](bool grouped) {
            auto target_result = renderer->create_target(
                TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                                 TargetAlpha::Opaque});
            Painter painter;
            painter.fill_rect(Rect{Point{}, Size{96.0F, 96.0F}},
                              Color::from_srgb8(255, 0, 0, 255));
            const GlassMaterial glass = functional_glass();
            if (grouped) {
                auto group = painter.material_group(MaterialGroupId{3}, 8.0F);
                painter.draw_material(
                    Shape::rounded_rect(
                        Rect{Point{12.0F, 56.0F}, Size{16.0F, 16.0F}}, 8.0F),
                    Material::glass(glass));
                painter.draw_material(
                    Shape::rounded_rect(
                        Rect{Point{32.0F, 56.0F}, Size{16.0F, 16.0F}}, 8.0F),
                    Material::glass(glass));
            } else {
                painter.draw_material(
                    Shape::rounded_rect(
                        Rect{Point{12.0F, 56.0F}, Size{16.0F, 16.0F}}, 8.0F),
                    Material::glass(glass));
                painter.draw_material(
                    Shape::rounded_rect(
                        Rect{Point{32.0F, 56.0F}, Size{16.0F, 16.0F}}, 8.0F),
                    Material::glass(glass));
            }
            RenderFrameInfo info;
            info.surface = kSurface;
            info.logical_size = Size{96.0F, 96.0F};
            info.pixel_size = extent;
            info.scale = Scale{1.0F};
            const Result<RenderFrame> frame = painter.finish(info);
            CHECK(frame.has_value());
            const Result<Submission> submitted =
                renderer->render(*frame, *target_result, options);
            if (!submitted.has_value()) {
                std::printf("material_render_tests: group case render "
                            "failed: %s\n",
                            submitted.error().message().c_str());
            }
            CHECK(submitted.has_value());
            Result<CapturedImage> read =
                renderer->read_pixels(*target_result);
            if (!read.has_value()) {
                std::printf("material_render_tests: group case readback "
                            "failed: %s\n",
                            read.error().message().c_str());
            }
            CHECK(read.has_value());
            return read;
        };
        const Result<CapturedImage> merged = render(true);
        const Result<CapturedImage> separate = render(false);
        CHECK(merged.has_value());
        CHECK(separate.has_value());
        // The midpoint between the shapes (30, 64): grouped => the merged
        // material is present (a tinted value with g/b content);
        // ungrouped => no material, only the black premultiplied shadows
        // darkening the red's brightness while g/b stay at zero.
        CHECK(pixel_at(*merged, 30, 64).g > 10);
        CHECK(pixel_at(*separate, 30, 64).g == 0);
        CHECK(pixel_at(*merged, 30, 64).b > 10);
        // Far outside both: no material either way.
        CHECK(near_pixel(pixel_at(*merged, 90, 90), bytes(255, 0, 0, 255),
                         kByteTolerance));
    }

    // --- Shadow-carrying solid (RaisedContent recipe). ------------------
    {
        std::printf("case: shadow\n");
        const PixelSize extent{96, 96};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);

        Painter painter;
        painter.draw_material(
            Shape::rounded_rect(Rect{Point{24.0F, 20.0F}, Size{32.0F, 24.0F}},
                                 10.0F),
            light.material_for(SurfaceRole::RaisedContent));
        RenderFrameInfo info;
        info.surface = kSurface;
        info.logical_size = Size{96.0F, 96.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK_RESULT(frame, "shadow case frame");
        CHECK_RESULT(renderer->render(*frame, target, options),
                     "shadow case render");
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK_RESULT(read, "shadow case readback");

        // The fill itself is the raised-content color.
        const Srgb8 fill = light.colors().raised_content.to_srgb8();
        CHECK(near_pixel(pixel_at(*read, 40, 32),
                         bytes(fill.r, fill.g, fill.b, 255), kByteTolerance));
        // Just below the bottom edge the soft shadow darkens the
        // background; beyond the shadow reach the background is intact.
        const PixelRgba shadow_below = pixel_at(*read, 40, 46);
        const PixelRgba shadow_further = pixel_at(*read, 40, 47);
        const PixelRgba shadow_far = pixel_at(*read, 40, 60);
        std::printf("shadow below: %u,%u,%u below2: %u,%u,%u far: %u,%u,%u"
                    "\n",
                    shadow_below.r, shadow_below.g, shadow_below.b,
                    shadow_further.r, shadow_further.g, shadow_further.b,
                    shadow_far.r, shadow_far.g, shadow_far.b);
        CHECK(shadow_below.r < 238);
        CHECK(shadow_below.r < shadow_far.r);
        CHECK(near_pixel(shadow_far, bytes(240, 240, 240, 255), 2));
    }

    // --- Full versus partial redraw agreement with material draws. ------
    {
        std::printf("case: damage\n");
        const PixelSize extent{96, 96};
        const auto record = [&](float content_x) {
            Painter painter;
            painter.fill_rect(Rect{Point{content_x, 0.0F}, Size{20.0F, 96.0F}},
                              Color::from_srgb8(0, 0, 255, 255));
            const FrostMaterial frost = panel_frost(light);
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{16.0F, 16.0F}, Size{40.0F, 40.0F}},
                                     12.0F),
                Material::frost(frost));
            RenderFrameInfo info;
            info.surface = kSurface;
            info.logical_size = Size{96.0F, 96.0F};
            info.pixel_size = extent;
            info.scale = Scale{1.0F};
            info.full_damage = false;
            return painter.finish(info);
        };
        // A: content at 4; B: content moved to 44 (under the frost).
        const Result<RenderFrame> first = record(4.0F);
        CHECK_RESULT(first, "damage case first frame");

        auto target_partial_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        RenderTarget target_partial = std::move(*target_partial_result);
        CHECK_RESULT(renderer->render(*first, target_partial, options),
                     "damage case first render");

        const Result<RenderFrame> second = record(44.0F);
        CHECK_RESULT(second, "damage case second frame");
        const Result<Submission> partial =
            renderer->render(*second, target_partial, options);
        CHECK_RESULT(partial, "damage case partial render");
        CHECK(partial->stats().damaged_pixels < extent.pixels());

        // A fresh surface with a full-damage frame of the same scene.
        const Result<RenderFrame> fresh = [&] {
            Painter painter;
            painter.fill_rect(Rect{Point{44.0F, 0.0F}, Size{20.0F, 96.0F}},
                              Color::from_srgb8(0, 0, 255, 255));
            const FrostMaterial frost = panel_frost(light);
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{16.0F, 16.0F}, Size{40.0F, 40.0F}},
                                     12.0F),
                Material::frost(frost));
            RenderFrameInfo info;
            info.surface = SurfaceId{2, 1};
            info.logical_size = Size{96.0F, 96.0F};
            info.pixel_size = extent;
            info.scale = Scale{1.0F};
            return painter.finish(info);
        }();
        CHECK_RESULT(fresh, "damage case fresh frame");
        auto target_full_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        RenderTarget target_full = std::move(*target_full_result);
        CHECK_RESULT(renderer->render(*fresh, target_full, options),
                     "damage case full render");

        const Result<CapturedImage> partial_read =
            renderer->read_pixels(target_partial);
        CHECK_RESULT(partial_read, "damage case partial readback");
        const Result<CapturedImage> full_read =
            renderer->read_pixels(target_full);
        CHECK_RESULT(full_read, "damage case full readback");
        int mismatches = 0;
        for (std::uint32_t y = 0; y < extent.height; ++y) {
            for (std::uint32_t x = 0; x < extent.width; ++x) {
                const PixelRgba a = pixel_at(*partial_read, x, y);
                const PixelRgba b = pixel_at(*full_read, x, y);
                if (!near_pixel(a, b, kByteTolerance)) {
                    ++mismatches;
                }
            }
        }
        CHECK_EQ(mismatches, 0);
    }

    // --- The recipe parameters scale with the frame scale. ---------------
    std::printf("case: scales\n");
    for (const float scale : {1.25F, 1.5F, 2.0F}) {
        const std::uint32_t size = std::uint32_t(96.0F * scale);
        const PixelSize extent{size, size};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);

        Painter painter;
        painter.fill_rect(Rect{Point{}, Size{96.0F, 96.0F}},
                          Color::from_srgb8(255, 0, 0, 255));
        const FrostMaterial frost = panel_frost(light);
        painter.draw_material(
            Shape::rounded_rect(Rect{Point{8.0F, 8.0F}, Size{28.0F, 28.0F}},
                                 10.0F),
            Material::frost(frost));
        RenderFrameInfo info;
        info.surface = kSurface;
        info.logical_size = Size{96.0F, 96.0F};
        info.pixel_size = extent;
        info.scale = Scale{scale};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK_RESULT(frame, "scale case frame");
        CHECK_RESULT(renderer->render(*frame, target, options),
                     "scale case render");
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK_RESULT(read, "scale case readback");
        // The interior mix is the same logical recipe at every scale.
        const Srgb8 tint = light.colors().raised_content.to_srgb8();
        const PixelRgba expected =
            linear_mix(255, 0, 0, tint.r, tint.g, tint.b, frost.tint_weight);
        CHECK(near_pixel(pixel_at(*read, std::uint32_t(22.0F * scale),
                                  std::uint32_t(22.0F * scale)),
                         expected, kByteTolerance));
    }

    // --- Reduced transparency resolves a solid in the same shape. -------
    {
        std::printf("case: reduced\n");
        const PixelSize extent{64, 64};
        AppearancePreferences reduced;
        reduced.transparency = TransparencyPreference::Reduced;
        const AppearanceSnapshot snapshot =
            AppearanceSnapshot::resolve(reduced, 2);
        CHECK(snapshot.material_for(SurfaceRole::FloatingPanel).is_solid());

        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);
        Painter painter;
        const Material solid_recipe =
            snapshot.material_for(SurfaceRole::FloatingPanel);
        painter.draw_material(
            Shape::rounded_rect(Rect{Point{8.0F, 8.0F}, Size{24.0F, 24.0F}},
                                 8.0F),
            solid_recipe);
        RenderFrameInfo info;
        info.surface = kSurface;
        info.logical_size = Size{64.0F, 64.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK_RESULT(frame, "reduced case frame");
        CHECK_RESULT(renderer->render(*frame, target, options),
                     "reduced case render");
        const Result<CapturedImage> read = renderer->read_pixels(target);
        CHECK_RESULT(read, "reduced case readback");
        // The solid recipe fills exactly (interior pixel).
        const Color fill = solid_recipe.solid().color;
        const Srgb8 encoded = fill.to_srgb8();
        CHECK(near_pixel(pixel_at(*read, 20, 20),
                         bytes(encoded.r, encoded.g, encoded.b, 255),
                         kByteTolerance));
    }

    // --- Debug luminance statistics over target regions. -----------------
    {
        std::printf("case: luminance\n");
        const PixelSize extent{96, 96};
        auto target_result = renderer->create_target(
            TargetDescriptor{extent, TargetFormat::Rgba8SrgbEncoded,
                             TargetAlpha::Opaque});
        CHECK(target_result.has_value());
        RenderTarget target = std::move(*target_result);
        Painter painter;
        painter.fill_rect(Rect{Point{}, Size{48.0F, 96.0F}},
                          Color::from_srgb8(255, 255, 255, 255));
        painter.fill_rect(Rect{Point{48.0F, 0.0F}, Size{48.0F, 96.0F}},
                          Color::from_srgb8(0, 0, 0, 255));
        // A checker band in the black half: 6-pixel white cells at a
        // 12-pixel pitch, alternating with the black background.
        for (int i = 0; i < 4; ++i) {
            painter.fill_rect(
                Rect{Point{48.0F + float(i) * 12.0F, 40.0F},
                     Size{6.0F, 16.0F}},
                Color::from_srgb8(255, 255, 255, 255));
        }
        RenderFrameInfo info;
        info.surface = kSurface;
        info.logical_size = Size{96.0F, 96.0F};
        info.pixel_size = extent;
        info.scale = Scale{1.0F};
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK_RESULT(frame, "luminance case frame");
        CHECK_RESULT(renderer->render(*frame, target, options),
                     "luminance case render");

        const Result<LuminanceStatistics> white_region = renderer->read_luminance(
            target, Rect{Point{4.0F, 4.0F}, Size{32.0F, 32.0F}});
        if (!white_region.has_value()) {
            std::printf("luminance white region failed: %s\n",
                        white_region.error().message().c_str());
        }
        CHECK(white_region.has_value());
        CHECK_NEAR(white_region->mean, 1.0, 0.02);
        CHECK_NEAR(white_region->deviation, 0.0, 0.05);
        const Result<LuminanceStatistics> black_region = renderer->read_luminance(
            target, Rect{Point{52.0F, 4.0F}, Size{32.0F, 32.0F}});
        CHECK(black_region.has_value());
        CHECK_NEAR(black_region->mean, 0.0, 0.02);
        const Result<LuminanceStatistics> checker_region =
            renderer->read_luminance(
                target,
                Rect{Point{48.0F, 40.0F}, Size{48.0F, 16.0F}});
        if (checker_region.has_value()) {
            std::printf("checker stats: mean %.3f dev %.3f\n",
                        checker_region->mean, checker_region->deviation);
        }
        CHECK(checker_region.has_value());
        CHECK_NEAR(checker_region->mean, 0.5, 0.06);
        CHECK(checker_region->deviation > 0.3);
        // A region fully outside the target is rejected.
        CHECK(!renderer->read_luminance(
                  target, Rect{Point{200.0F, 200.0F}, Size{64.0F, 64.0F}})
                  .has_value());
    }

    return ::fluido::test::summary("material_render_tests");
}
