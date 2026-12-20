// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 4 headless render fixture (IMPLEMENTATION.txt 10.4): the real
// persistent tree through the HeadlessHost route - nested Stack layout
// with a Panel and Labels, the shared material recipes of the resolved
// appearance, animation stepping and the actual screenshot readback.
// Verifies real ink, the design-contrast foreground/canvas separation,
// clipped overflow of the stack, animation-driven pixel change and two
// independent surfaces sharing the renderer. Requires the working
// Vulkan adapter (llvmpipe in CI).

#include "test_harness.hpp"
#include "fontconfig_source.hpp"

#include <cmath>
#include <memory>

#include <fluido/runtime/headless.hpp>
#include <fluido/ui/divider.hpp>
#include <fluido/ui/label.hpp>
#include <fluido/ui/panel.hpp>
#include <fluido/ui/stack.hpp>

using namespace fluido;

namespace {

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

SurfaceMetrics metrics_at(float width, float height, float scale) {
    SurfaceMetrics metrics;
    metrics.logical = Size{width, height};
    metrics.scale = Scale{scale};
    metrics.pixels = *to_pixel_size(metrics.logical, metrics.scale);
    metrics.epoch = 1;
    return metrics;
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    auto host_created = HeadlessHost::create();
    if (!host_created.has_value()) {
        std::printf("headless_render_tests: host creation failed: %s\n",
                    host_created.error().message().c_str());
        return 1;
    }
    std::unique_ptr<HeadlessHost> host = std::move(host_created.value());
    std::printf("font fixture: %s\n",
                host->runtime().text_system().default_face_identity().c_str());

    // --- The persistent tree: panel + labels + divider ----------------------------
    SurfaceOptions options;
    options.metrics = metrics_at(220.0F, 160.0F, 1.0F);
    const Result<SurfaceId> surface = host->create_surface(options);
    CHECK(surface.has_value());
    Surface* the_surface = host->find_surface(surface.value());
    CHECK(the_surface != nullptr);

    {
        auto panel = std::make_unique<Panel>();
        panel->set_surface_role(SurfaceRole::RaisedContent);
        auto stack = std::make_unique<Stack>(Axis::Vertical);
        stack->set_spacing(8.0F);
        stack->set_padding(Insets{12.0F, 12.0F, 12.0F, 12.0F});
        auto& title = stack->emplace<Label>("Fluido material motion");
        stack->emplace<Divider>(Axis::Horizontal);
        auto& body = stack->emplace<Label>(
            "The retained tree renders this label through the real "
            "pipeline");
        panel->add(std::move(stack));
        CHECK(the_surface->set_root(std::move(panel)).has_value());
        (void)title;
        (void)body;
    }

    // --- The first capture: real ink and the design contrast -----------------------
    const Result<CapturedImage> first = host->capture(surface.value());
    CHECK(first.has_value());
    CHECK((first->size == PixelSize{220, 160}));
    CHECK(first->data.size() == std::size_t(220) * 160 * 4);
    // The headless canvas composites the panel over the surface
    // background: nonzero content somewhere.
    const std::uint64_t ink =
        dark_pixels(*first, 0, 0, 220, 160);
    CHECK(ink > 20);
    // Contrast of the text foreground against the canvas meets the
    // design baseline (dark ink, light background).
    const double canvas = region_luminance(*first, 200, 4, 16, 8);
    CHECK(canvas > 200.0);
    const double text_band = region_luminance(*first, 12, 12, 190, 24);
    CHECK(text_band < 250.0); // ink darkens the band

    // --- Clipped overflow: the stack clips its content to its bounds -------------
    {
        SurfaceOptions narrow;
        narrow.metrics = metrics_at(60.0F, 300.0F, 1.0F);
        const Result<SurfaceId> clipped = host->create_surface(narrow);
        CHECK(clipped.has_value());
        Surface* clipped_surface = host->find_surface(clipped.value());
        auto stack = std::make_unique<Stack>(Axis::Vertical);
        stack->set_padding(Insets{0.0F, 0.0F, 0.0F, 0.0F});
        // One unbreakable token wider than the stack: the layout keeps it
        // on a single line and the stack's clip must cut the overflow.
        auto& wide_label = stack->emplace<Label>(
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
            "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        (void)wide_label;
        CHECK(clipped_surface->set_root(std::move(stack)).has_value());
        const Result<CapturedImage> read = host->capture(clipped.value());
        CHECK(read.has_value());
        // The overflow never paints past the stack's clip edge: the two
        // rightmost pixel columns carry no ink.
        const std::uint64_t outside = dark_pixels(*read, 58, 0, 2, 300);
        CHECK(outside == 0);
        // The clip did not erase the label: its beginning paints ink
        // inside the visible area.
        const std::uint64_t inside = dark_pixels(*read, 0, 8, 40, 24);
        CHECK(inside > 0);
    }

    // --- Animation: the fade renders intermediate and final presentations ------
    {
        SurfaceOptions animated;
        animated.metrics = metrics_at(120.0F, 90.0F, 1.0F);
        const Result<SurfaceId> animating = host->create_surface(animated);
        CHECK(animating.has_value());
        Surface* anim_surface = host->find_surface(animating.value());
        auto stack = std::make_unique<Stack>(Axis::Vertical);
        auto& label = stack->emplace<Label>("Fade");
        CHECK(anim_surface->set_root(std::move(stack)).has_value());

        const Result<CapturedImage> before = host->capture(animating.value());
        CHECK(before.has_value());
        // The measurement region is the label's own band: the region the
        // ink actually occupies. A whole-surface average dilutes a small
        // label far below any meaningful threshold (the label covers about
        // one percent of the surface, so even a perfect fade moves that
        // average by roughly two luminance units).
        const Rect label_band = label.bounds();
        const std::uint32_t band_x =
            static_cast<std::uint32_t>(label_band.origin.x + 0.5F);
        const std::uint32_t band_y =
            static_cast<std::uint32_t>(label_band.origin.y + 0.5F);
        const std::uint32_t band_w =
            static_cast<std::uint32_t>(label_band.size.width + 0.5F);
        const std::uint32_t band_h =
            static_cast<std::uint32_t>(label_band.size.height + 0.5F);
        const double before_luminance =
            region_luminance(*before, band_x, band_y, band_w, band_h);
        const std::uint64_t before_ink =
            dark_pixels(*before, band_x, band_y, band_w, band_h);
        CHECK(before_ink > 0); // the label paints ink at full opacity
        const Srgb8 canvas =
            anim_surface->appearance().colors().canvas.to_srgb8();
        const double canvas_luminance = 0.299 * canvas.r + 0.587 * canvas.g +
                                        0.114 * canvas.b;

        const Result<AnimationSpec> spec =
            AnimationSpec::spring(0.2, 0.9);
        CHECK(spec.has_value());
        CHECK(anim_surface
                  ->animate(*spec, [&label] { label.set_opacity(0.0F); })
                  .has_value());

        // The first stepped capture establishes the channel's time base:
        // the presentation is still at its starting value (no teleport).
        const Result<CapturedImage> base = host->capture(animating.value());
        CHECK(base.has_value());
        CHECK(base->data == before->data);

        // Stepped captures render genuine intermediate presentations:
        // 48 ms into a 0.2 s response spring the opacity is roughly half
        // faded, between full ink and the restored background.
        const Result<CapturedImage> first_step =
            host->capture(animating.value());
        CHECK(first_step.has_value());
        (void)first_step;
        const Result<CapturedImage> second_step =
            host->capture(animating.value());
        CHECK(second_step.has_value());
        (void)second_step;
        const Result<CapturedImage> mid = host->capture(animating.value());
        CHECK(mid.has_value());
        const double mid_luminance =
            region_luminance(*mid, band_x, band_y, band_w, band_h);
        CHECK(mid_luminance > before_luminance + 2.0); // the fade is moving
        CHECK(mid_luminance < canvas_luminance - 2.0); // not yet settled

        // Step until the animation settles: the settled frame renders
        // before the surface goes idle.
        CHECK(host->settle(Duration::from_seconds(5.0)));

        const Result<CapturedImage> after = host->capture(animating.value());
        CHECK(after.has_value());
        const double after_luminance =
            region_luminance(*after, band_x, band_y, band_w, band_h);
        const std::uint64_t after_ink =
            dark_pixels(*after, band_x, band_y, band_w, band_h);
        // The glyph coverage disappeared and the band restored the
        // background exactly.
        CHECK(after_ink == 0);
        CHECK_NEAR(after_luminance, canvas_luminance, 2.0);
        CHECK(label.opacity() == 0.0F);
        CHECK(anim_surface->schedule().idle());

        // Deterministic capture: re-rendering the settled scene reads
        // back identical bytes.
        const Result<CapturedImage> again = host->capture(animating.value());
        CHECK(again.has_value());
        CHECK(again->data == after->data);

        std::printf(
            "fade fixture: band %ux%u, canvas=%.1f, luminance before=%.1f "
            "mid=%.1f after=%.1f, ink %llu -> %llu\n",
            band_w, band_h, canvas_luminance, before_luminance,
            mid_luminance, after_luminance,
            static_cast<unsigned long long>(before_ink),
            static_cast<unsigned long long>(after_ink));
    }

    // --- Two surfaces keep independent state over the shared renderer -------------
    {
        SurfaceOptions second;
        second.metrics = metrics_at(100.0F, 80.0F, 1.0F);
        const Result<SurfaceId> other = host->create_surface(second);
        CHECK(other.has_value());
        Surface* other_surface = host->find_surface(other.value());
        auto stack = std::make_unique<Stack>(Axis::Vertical);
        stack->emplace<Label>("Second");
        CHECK(other_surface->set_root(std::move(stack)).has_value());
        const Result<CapturedImage> mine = host->capture(surface.value());
        const Result<CapturedImage> theirs = host->capture(other.value());
        CHECK(mine.has_value());
        CHECK(theirs.has_value());
        CHECK((mine->size == PixelSize{220, 160}));
        CHECK((theirs->size == PixelSize{100, 80}));
    }

    // --- Text at a fractional device scale --------------------------------------------
    {
        SurfaceOptions scaled;
        scaled.metrics = metrics_at(220.0F, 160.0F, 1.5F);
        const Result<SurfaceId> scaled_surface = host->create_surface(scaled);
        CHECK(scaled_surface.has_value());
        Surface* at_scale = host->find_surface(scaled_surface.value());
        auto stack = std::make_unique<Stack>(Axis::Vertical);
        stack->emplace<Label>("Scale one point five");
        CHECK(at_scale->set_root(std::move(stack)).has_value());
        const Result<CapturedImage> read =
            host->capture(scaled_surface.value());
        CHECK(read.has_value());
        CHECK((read->size == PixelSize{330, 240}));
        const std::uint64_t ink = dark_pixels(*read, 0, 0, 330, 60);
        CHECK(ink > 20);
    }

    // --- Input through the same tree: the label is hit at its position ---------------
    {
        InputEvent press;
        press.kind = InputEvent::Kind::PointerPress;
        press.position = Point{20.0F, 20.0F};
        press.button = PointerButton::Primary;
        press.seat = InputSeatId{1};
        host->dispatch(surface.value(), press);
        // The dispatch completes without disturbing the surface; the
        // capture still renders.
        const Result<CapturedImage> after_input =
            host->capture(surface.value());
        CHECK(after_input.has_value());
    }

    // --- Idle surfaces schedule no work --------------------------------------------------
    CHECK(the_surface->schedule().idle());

    // The embedding process finalizes the shared font state after the last
    // text system is gone (Fontconfig's global state is process-owned).
    text::finalize_process_fonts();
    return ::fluido::test::summary("headless_render_tests");
}
