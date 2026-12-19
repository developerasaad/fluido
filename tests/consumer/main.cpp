// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Installed-package consumer: exercises the public foundation and graphics
// surface exactly as an external application would, through public headers
// and the fluido::fluido target only.

#include <fluido/fluido.hpp>

#include <cstdio>

int main() {
    using fluido::to_pixel_size;

    const fluido::Size logical{100.0F, 50.0F};
    const fluido::Scale fractional{1.5F};
    const auto pixels = to_pixel_size(logical, fractional);
    if (!pixels || pixels->width != 150 || pixels->height != 75) {
        std::printf("consumer: checked conversion failed\n");
        return 1;
    }

    // A rejected conversion carries a diagnostic through Result.
    const auto rejected = to_pixel_size(logical, fluido::Scale{0.0F});
    if (rejected || rejected.error().code() != fluido::ErrorCode::InvalidArgument) {
        std::printf("consumer: invalid input was not rejected\n");
        return 1;
    }

    // Color roundtrip through the explicit sRGB boundary.
    const fluido::Color accent = fluido::Color::from_srgb8(63, 81, 181, 255);
    const fluido::Srgb8 back = accent.to_srgb8();
    if (back.r != 63 || back.g != 81 || back.b != 181 || back.a != 255) {
        std::printf("consumer: color roundtrip failed\n");
        return 1;
    }

    // Transform inversion with a singular rejection.
    const auto inverse = fluido::Transform::translation(4.0F, -8.0F).inverted();
    if (!inverse || !(inverse->map({0.0F, 0.0F}) == fluido::Point{-4.0F, 8.0F})) {
        std::printf("consumer: transform inversion failed\n");
        return 1;
    }
    const auto singular = fluido::Transform::scaling(0.0F, 1.0F).inverted();
    if (singular || singular.error().code() != fluido::ErrorCode::InvalidArgument) {
        std::printf("consumer: singular transform was not rejected\n");
        return 1;
    }

    // Monotonic time arithmetic and identity handles.
    const fluido::MonotonicTime start =
        fluido::MonotonicTime::from_nanoseconds(1'000);
    const auto later = start + fluido::Duration::from_microseconds(1.5);
    if ((later - start).count_nanoseconds() != 1500) {
        std::printf("consumer: monotonic arithmetic failed\n");
        return 1;
    }
    const fluido::ViewId view{1, 1};
    if (!view.is_valid()) {
        std::printf("consumer: identity handle invalid\n");
        return 1;
    }

    // Graphics CPU surface: a recording through the public Painter with
    // scopes, and the immutable frame contract, without a native window.
    {
        fluido::Painter painter;
        {
            auto clip = painter.clip(fluido::Rect{fluido::Point{}, fluido::Size{40.0F, 40.0F}});
            painter.fill_rect(fluido::Rect{fluido::Point{4.0F, 4.0F},
                                           fluido::Size{10.0F, 10.0F}},
                              fluido::Color::from_srgb8(255, 0, 0, 255));
        }
        fluido::RenderFrameInfo info;
        info.surface = fluido::SurfaceId{1, 1};
        info.logical_size = fluido::Size{40.0F, 40.0F};
        info.pixel_size = fluido::PixelSize{40, 40};
        info.scale = fluido::Scale{1.0F};
        auto frame = painter.finish(info);
        if (!frame || frame->pixel_size().width != 40) {
            std::printf("consumer: graphics recording failed\n");
            return 1;
        }
        // The shape and material values of the public graphics types.
        const fluido::Shape shape =
            fluido::Shape::rounded_rect(
                fluido::Rect{fluido::Point{}, fluido::Size{10.0F, 10.0F}}, 2.0F);
        const fluido::Material material =
            fluido::Material::solid(fluido::SolidMaterial{
                fluido::Color::from_linear(0.5F, 0.5F, 0.5F, 1.0F)});
        if (!shape.is_valid() || !material.is_valid()) {
            std::printf("consumer: graphics values invalid\n");
            return 1;
        }
    }

    std::printf("consumer: fluido %.*s foundation and graphics contracts satisfied\n",
                static_cast<int>(fluido::version_string().size()),
                fluido::version_string().data());
    return 0;
}
