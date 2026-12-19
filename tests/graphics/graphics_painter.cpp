// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Painter recording tests: ordered display lists, balanced and checked
// scopes, finish validation and the frame contract.

#include "scene.hpp"

#include "test_harness.hpp"

#include <fluido/graphics/painter.hpp>

using namespace fluido;

namespace {

const SurfaceId kSurface{1, 1};

RenderFrameInfo frame_info(Size logical, PixelSize pixels, float scale) {
    RenderFrameInfo info;
    info.surface = kSurface;
    info.scene_generation = 1;
    info.logical_size = logical;
    info.pixel_size = pixels;
    info.scale = Scale{scale};
    return info;
}

} // namespace

int main() {
    // Recording order and payload.
    {
        Painter painter;
        painter.fill_rect(Rect{Point{}, Size{10.0F, 10.0F}},
                          Color::from_linear(1.0F, 0.0F, 0.0F, 1.0F));
        painter.fill_ellipse(Rect{Point{20.0F, 0.0F}, Size{10.0F, 10.0F}},
                              Color::from_linear(0.0F, 1.0F, 0.0F, 1.0F));
        const Result<RenderFrame> frame =
            painter.finish(frame_info(Size{40.0F, 40.0F}, PixelSize{40, 40}, 1.0F));
        CHECK(frame.has_value());
        const DisplayList& list = frame->display_list();
        CHECK(list.commands().size() == 2);
        CHECK(list.commands()[0].kind == DisplayList::Kind::Draw);
        CHECK(list.commands()[0].draw.form == DisplayList::Draw::Form::Shape);
        CHECK(list.commands()[0].draw.shape.kind == ShapeKind::Rectangle);
        CHECK(list.commands()[1].draw.shape.kind == ShapeKind::Ellipse);
        CHECK(list.is_balanced());
    }

    // Scoped clip, transform and opacity record matching push/pop commands.
    {
        Painter painter;
        {
            auto clip = painter.clip(Rect{Point{}, Size{20.0F, 20.0F}});
            {
                auto transform =
                    painter.transform(Transform::translation(5.0F, 5.0F));
                painter.fill_rect(Rect{Point{}, Size{10.0F, 10.0F}},
                                  Color::from_linear(1.0F, 1.0F, 1.0F, 1.0F));
            }
        }
        const Result<RenderFrame> frame =
            painter.finish(frame_info(Size{40.0F, 40.0F}, PixelSize{40, 40}, 1.0F));
        CHECK(frame.has_value());
        const DisplayList& list = frame->display_list();
        CHECK(list.commands().size() == 5);
        CHECK(list.commands()[0].kind == DisplayList::Kind::PushClip);
        CHECK(list.commands()[1].kind == DisplayList::Kind::PushTransform);
        CHECK(list.commands()[2].kind == DisplayList::Kind::Draw);
        CHECK(list.commands()[3].kind == DisplayList::Kind::PopTransform);
        CHECK(list.commands()[3].kind == DisplayList::Kind::PopTransform);
        CHECK(list.commands()[4].kind == DisplayList::Kind::PopClip);
        // The clip command payload survives.
        CHECK((list.commands()[0].clip ==
              Rect{Point{}, Size{20.0F, 20.0F}}));
    }

    // A scope token held open across finish() fails deterministically;
    // releasing it afterwards appends the pop to the recording, which the
    // next finish() accepts again.
    {
        Painter painter;
        auto held = painter.clip(Rect{Point{}, Size{20.0F, 20.0F}});
        const Result<RenderFrame> frame =
            painter.finish(frame_info(Size{40.0F, 40.0F}, PixelSize{40, 40}, 1.0F));
        CHECK(!frame.has_value());
        CHECK(frame.error().code() == ErrorCode::InvalidState);
    }

    // Invalid inputs fail finish.
    {
        Painter painter;
        painter.fill_rect(Rect{Point{}, Size{10.0F, 10.0F}},
                          Color::from_linear(1.0F, 0.0F, 0.0F, 1.0F));
        // A NaN-sized rect invalidates the recording.
        painter.fill_rect(Rect{Point{}, Size{std::nanf(""), 10.0F}},
                          Color::from_linear(1.0F, 0.0F, 0.0F, 1.0F));
        const Result<RenderFrame> frame =
            painter.finish(frame_info(Size{40.0F, 40.0F}, PixelSize{40, 40}, 1.0F));
        CHECK(!frame.has_value());
    }

    // Opacity out of range fails the recording.
    {
        Painter painter;
        (void)painter.opacity(2.0F);
        const Result<RenderFrame> frame =
            painter.finish(frame_info(Size{40.0F, 40.0F}, PixelSize{40, 40}, 1.0F));
        CHECK(!frame.has_value());
    }

    // Group scopes record begin/end with the opacity.
    {
        Painter painter;
        {
            auto group = painter.group(0.5F);
            painter.fill_rect(Rect{Point{}, Size{10.0F, 10.0F}},
                              Color::from_linear(1.0F, 0.0F, 0.0F, 1.0F));
        }
        const Result<RenderFrame> frame =
            painter.finish(frame_info(Size{40.0F, 40.0F}, PixelSize{40, 40}, 1.0F));
        CHECK(frame.has_value());
        const DisplayList& list = frame->display_list();
        CHECK(list.commands().size() == 3);
        CHECK(list.commands()[0].kind == DisplayList::Kind::BeginGroup);
        CHECK_NEAR(list.commands()[0].group_opacity, 0.5F, 1e-6F);
        CHECK(list.commands()[2].kind == DisplayList::Kind::EndGroup);
    }

    // finish() validation of the frame info: the default surface identity
    // is rejected.
    {
        Painter painter;
        RenderFrameInfo info = frame_info(Size{40.0F, 40.0F}, PixelSize{40, 40}, 1.0F);
        info.surface = SurfaceId{};
        const Result<RenderFrame> bad_surface = painter.finish(info);
        CHECK(!bad_surface.has_value());
        CHECK(bad_surface.error().code() == ErrorCode::InvalidArgument);
    }
    {
        Painter painter;
        RenderFrameInfo info = frame_info(Size{40.0F, 40.0F}, PixelSize{40, 40}, 1.0F);
        info.pixel_size = PixelSize{41, 40}; // mismatch with logical conversion
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK(!frame.has_value());
    }
    {
        Painter painter;
        RenderFrameInfo info = frame_info(Size{40.0F, 40.0F}, PixelSize{40, 40}, 1.0F);
        info.scene_generation = 0;
        const Result<RenderFrame> frame = painter.finish(info);
        CHECK(!frame.has_value());
    }

    // Fractional scale conversion is accepted when consistent.
    {
        Painter painter;
        painter.fill_rect(Rect{Point{}, Size{40.0F, 40.0F}},
                          Color::from_linear(1.0F, 0.0F, 0.0F, 1.0F));
        const Result<RenderFrame> frame = painter.finish(
            frame_info(Size{32.0F, 32.0F}, PixelSize{40, 40}, 1.25F));
        CHECK(frame.has_value());
        CHECK((frame->pixel_size() == PixelSize{40, 40}));
        CHECK_NEAR(frame->scale().value, 1.25F, 1e-6F);
    }

    // Frame metadata accessors.
    {
        Painter painter;
        painter.fill_rect(Rect{Point{}, Size{10.0F, 10.0F}},
                          Color::from_linear(1.0F, 0.0F, 0.0F, 1.0F));
        RenderFrameInfo info = frame_info(Size{40.0F, 40.0F}, PixelSize{40, 40}, 1.0F);
        info.full_damage = false;
        auto frame = painter.finish(info);
        CHECK(frame.has_value());
        CHECK(frame->surface() == kSurface);
        CHECK(frame->scene_generation() == 1);
        CHECK(!frame->full_damage());
        // A moved-from frame is invalid; the moved-to frame works.
        RenderFrame moved = std::move(*frame);
        CHECK(moved.is_valid());
        CHECK(!frame->is_valid());
        CHECK(moved.display_list().commands().size() == 1);
    }

    // Path fills and strokes record with their payloads.
    {
        Painter painter;
        Path path;
        path.move_to(Point{0.0F, 0.0F});
        path.line_to(Point{10.0F, 0.0F});
        path.quadratic_to(Point{10.0F, 5.0F}, Point{10.0F, 10.0F});
        painter.fill_path(path, Color::from_linear(1.0F, 1.0F, 1.0F, 1.0F));
        StrokeStyle style;
        style.width = 2.0F;
        painter.stroke_path(path, style, Color::from_linear(0.0F, 0.0F, 0.0F, 1.0F));
        const Result<RenderFrame> frame =
            painter.finish(frame_info(Size{40.0F, 40.0F}, PixelSize{40, 40}, 1.0F));
        CHECK(frame.has_value());
        const DisplayList& list = frame->display_list();
        CHECK(list.commands().size() == 2);
        CHECK(list.commands()[0].draw.form == DisplayList::Draw::Form::PathFill);
        CHECK(list.commands()[0].draw.path.segments().size() == 3);
        CHECK(list.commands()[1].draw.form == DisplayList::Draw::Form::PathStroke);
        CHECK_NEAR(list.commands()[1].draw.stroke.width, 2.0F, 1e-6F);
    }

    return ::fluido::test::summary("graphics_painter_tests");
}
