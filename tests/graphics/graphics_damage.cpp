// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Scene damage tests: the display-list diff of addition, movement,
// removal, resize, opacity and clip changes.

#include "scene.hpp"

#include "test_harness.hpp"

#include <fluido/graphics/painter.hpp>

using namespace fluido;

namespace {

const SurfaceId kSurface{1, 1};

RenderFrameInfo info(Size logical, PixelSize pixels, bool full) {
    RenderFrameInfo frame_info;
    frame_info.surface = kSurface;
    frame_info.logical_size = logical;
    frame_info.pixel_size = pixels;
    frame_info.scale = Scale{1.0F};
    frame_info.full_damage = full;
    return frame_info;
}

Result<RenderFrame> frame_with_rect(const Rect& rect, PixelSize pixels,
                                    bool full = true) {
    Painter painter;
    painter.fill_rect(rect, Color::from_linear(1.0F, 0.0F, 0.0F, 1.0F));
    return painter.finish(info(Size{40.0F, 40.0F}, pixels, full));
}

} // namespace

int main() {
    const PixelSize kExtent{40, 40};

    // The first frame is always full damage.
    {
        SurfaceSceneState state;
        const Result<RenderFrame> frame =
            frame_with_rect(Rect{Point{0.0F, 0.0F}, Size{10.0F, 10.0F}}, kExtent, false);
        CHECK(frame.has_value());
        const DamageRegion damage = compute_scene_damage(state, *frame);
        CHECK(damage.is_full());
    }

    // An unchanged frame declares zero damage.
    {
        SurfaceSceneState state;
        const Result<RenderFrame> frame =
            frame_with_rect(Rect{Point{0.0F, 0.0F}, Size{10.0F, 10.0F}}, kExtent, false);
        state.has_last = true;
        state.extent = kExtent;
        state.last_list = frame->display_list();
        const DamageRegion damage = compute_scene_damage(state, *frame);
        CHECK(damage.is_empty());
    }

    // A full-damage declaration overrides any diff.
    {
        SurfaceSceneState state;
        const Result<RenderFrame> frame =
            frame_with_rect(Rect{Point{0.0F, 0.0F}, Size{10.0F, 10.0F}}, kExtent, true);
        state.has_last = true;
        state.extent = kExtent;
        state.last_list = frame->display_list();
        const DamageRegion damage = compute_scene_damage(state, *frame);
        CHECK(damage.is_full());
    }

    // A moved shape damages exactly the union of old and new bounds.
    {
        SurfaceSceneState state;
        const Result<RenderFrame> old_frame =
            frame_with_rect(Rect{Point{0.0F, 0.0F}, Size{10.0F, 10.0F}}, kExtent, false);
        const Result<RenderFrame> new_frame =
            frame_with_rect(Rect{Point{20.0F, 0.0F}, Size{10.0F, 10.0F}}, kExtent, false);
        state.has_last = true;
        state.extent = kExtent;
        state.last_list = old_frame->display_list();
        const DamageRegion damage = compute_scene_damage(state, *new_frame);
        CHECK(!damage.is_full());
        CHECK(!damage.is_empty());
        const Rect bounds = damage.bounding_rect(kExtent);
        CHECK_NEAR(bounds.left(), 0.0F, 1e-5F);
        CHECK_NEAR(bounds.top(), 0.0F, 1e-5F);
        CHECK_NEAR(bounds.right(), 30.0F, 1e-5F);
        CHECK_NEAR(bounds.bottom(), 10.0F, 1e-5F);
        CHECK(damage.pixel_count(kExtent) == 200);
    }

    // An added shape on an equal prefix damages only the added bounds.
    {
        SurfaceSceneState state;
        Painter old_painter;
        old_painter.fill_rect(Rect{Point{0.0F, 0.0F}, Size{5.0F, 5.0F}},
                              Color::from_linear(1.0F, 1.0F, 1.0F, 1.0F));
        const Result<RenderFrame> old_frame =
            old_painter.finish(info(Size{40.0F, 40.0F}, kExtent, false));
        Painter new_painter;
        new_painter.fill_rect(Rect{Point{0.0F, 0.0F}, Size{5.0F, 5.0F}},
                              Color::from_linear(1.0F, 1.0F, 1.0F, 1.0F));
        new_painter.fill_rect(Rect{Point{30.0F, 30.0F}, Size{5.0F, 5.0F}},
                              Color::from_linear(1.0F, 0.0F, 0.0F, 1.0F));
        const Result<RenderFrame> new_frame =
            new_painter.finish(info(Size{40.0F, 40.0F}, kExtent, false));
        state.has_last = true;
        state.extent = kExtent;
        state.last_list = old_frame->display_list();
        const DamageRegion damage = compute_scene_damage(state, *new_frame);
        const Rect bounds = damage.bounding_rect(kExtent);
        CHECK_NEAR(bounds.left(), 30.0F, 1e-5F);
        CHECK_NEAR(bounds.top(), 30.0F, 1e-5F);
        CHECK_NEAR(bounds.right(), 35.0F, 1e-5F);
        CHECK_NEAR(bounds.bottom(), 35.0F, 1e-5F);
        CHECK(damage.pixel_count(kExtent) == 25);
    }

    // A removed trailing shape damages its old bounds.
    {
        SurfaceSceneState state;
        Painter old_painter;
        old_painter.fill_rect(Rect{Point{0.0F, 0.0F}, Size{5.0F, 5.0F}},
                              Color::from_linear(1.0F, 1.0F, 1.0F, 1.0F));
        old_painter.fill_rect(Rect{Point{10.0F, 10.0F}, Size{5.0F, 5.0F}},
                              Color::from_linear(1.0F, 0.0F, 0.0F, 1.0F));
        const Result<RenderFrame> old_frame =
            old_painter.finish(info(Size{40.0F, 40.0F}, kExtent, false));
        Painter new_painter;
        new_painter.fill_rect(Rect{Point{0.0F, 0.0F}, Size{5.0F, 5.0F}},
                              Color::from_linear(1.0F, 1.0F, 1.0F, 1.0F));
        const Result<RenderFrame> new_frame =
            new_painter.finish(info(Size{40.0F, 40.0F}, kExtent, false));
        state.has_last = true;
        state.extent = kExtent;
        state.last_list = old_frame->display_list();
        const DamageRegion damage = compute_scene_damage(state, *new_frame);
        const Rect bounds = damage.bounding_rect(kExtent);
        CHECK_NEAR(bounds.left(), 10.0F, 1e-5F);
        CHECK_NEAR(bounds.right(), 15.0F, 1e-5F);
        CHECK(damage.pixel_count(kExtent) == 25);
    }

    // An extent change degrades to full damage.
    {
        SurfaceSceneState state;
        const Result<RenderFrame> frame =
            frame_with_rect(Rect{Point{0.0F, 0.0F}, Size{10.0F, 10.0F}},
                            PixelSize{40, 40}, false);
        state.has_last = true;
        state.extent = PixelSize{40, 40};
        state.last_list = frame->display_list();
        const Result<RenderFrame> resized =
            frame_with_rect(Rect{Point{0.0F, 0.0F}, Size{10.0F, 10.0F}},
                            PixelSize{48, 40}, false);
        const DamageRegion damage = compute_scene_damage(state, *resized);
        CHECK(damage.is_full());
    }

    // A changed opacity scope damages the whole scope extent, not an empty
    // footprint of the scope command itself.
    {
        const auto make = [&](float opacity) {
            Painter painter;
            {
                auto scope = painter.opacity(opacity);
                painter.fill_rect(Rect{Point{5.0F, 5.0F}, Size{10.0F, 10.0F}},
                                  Color::from_linear(1.0F, 1.0F, 1.0F, 1.0F));
            }
            return painter.finish(info(Size{40.0F, 40.0F}, kExtent, false));
        };
        const Result<RenderFrame> old_frame = make(0.5F);
        const Result<RenderFrame> new_frame = make(0.8F);
        SurfaceSceneState state;
        state.has_last = true;
        state.extent = kExtent;
        state.last_list = old_frame->display_list();
        const DamageRegion damage = compute_scene_damage(state, *new_frame);
        CHECK(!damage.is_empty());
        CHECK(damage.pixel_count(kExtent) == 100);
    }

    // A changed clip damages the clip region union.
    {
        const auto make = [&](float right) {
            Painter painter;
            {
                auto clip =
                    painter.clip(Rect{Point{0.0F, 0.0F}, Size{right, 40.0F}});
                painter.fill_rect(Rect{Point{0.0F, 0.0F}, Size{40.0F, 40.0F}},
                                  Color::from_linear(1.0F, 1.0F, 1.0F, 1.0F));
            }
            return painter.finish(info(Size{40.0F, 40.0F}, kExtent, false));
        };
        const Result<RenderFrame> old_frame = make(10.0F);
        const Result<RenderFrame> new_frame = make(20.0F);
        SurfaceSceneState state;
        state.has_last = true;
        state.extent = kExtent;
        state.last_list = old_frame->display_list();
        const DamageRegion damage = compute_scene_damage(state, *new_frame);
        // The scope extent of a clip is the union of the clipped draw
        // bounds with the clip rectangles: [0,10]x[0,40] and [0,20]x[0,40].
        CHECK(!damage.is_empty());
        CHECK(damage.pixel_count(kExtent) == 800);
    }

    // An image draw with a new generation (a re-created image) is unequal.
    {
        const auto make = [&](std::uint32_t generation) {
            Painter painter;
            painter.draw_image(Image(ImageId{1, generation}, PixelSize{4, 4},
                                     ImageAlpha::Straight),
                               Rect{Point{5.0F, 5.0F}, Size{10.0F, 10.0F}});
            return painter.finish(info(Size{40.0F, 40.0F}, kExtent, false));
        };
        const Result<RenderFrame> old_frame = make(1);
        const Result<RenderFrame> new_frame = make(2);
        SurfaceSceneState state;
        state.has_last = true;
        state.extent = kExtent;
        state.last_list = old_frame->display_list();
        const DamageRegion damage = compute_scene_damage(state, *new_frame);
        CHECK(!damage.is_empty());
        CHECK(damage.pixel_count(kExtent) == 100);
    }

    // DamageRegion bounding and merging.
    {
        DamageRegion damage;
        damage.add_rect(Rect{Point{0.0F, 0.0F}, Size{10.0F, 10.0F}});
        damage.add_rect(Rect{Point{20.0F, 0.0F}, Size{10.0F, 10.0F}});
        CHECK(!damage.is_full());
        CHECK(damage.pixel_count(kExtent) == 200);
        const Rect bounds = damage.bounding_rect(kExtent);
        CHECK_NEAR(bounds.right(), 30.0F, 1e-5F);
    }

    // DamageRegion caps into a full region.
    {
        DamageRegion damage;
        for (int i = 0; i < 20; ++i) {
            damage.add_rect(Rect{Point{float(i), 0.0F}, Size{2.0F, 2.0F}});
        }
        CHECK(damage.is_full());
        CHECK(damage.pixel_count(kExtent) == kExtent.pixels());
    }

    return ::fluido::test::summary("graphics_damage_tests");
}
