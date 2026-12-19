// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <optional>

#include <fluido/foundation/color.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Effective preference dimensions of DESIGN.txt 4.2. The Linux system
// preference adapter arrives with the platform phase; the deterministic
// default is light when no source provides a color appearance.
enum class ColorAppearance { System, Light, Dark };
enum class Density { Compact, Regular, Comfortable };
enum class ContrastPreference { Standard, Increased };
enum class TransparencyPreference { Standard, Reduced };
enum class MotionPreference { Standard, Reduced };
enum class BorderPreference { Standard, Emphasized };
enum class ActivityState { Active, Inactive };
enum class LayoutDirection { Ltr, Rtl };

// The effective appearance preferences of one resolving context: the host
// preference values plus explicit application/window overrides, already
// merged. The appearance resolver turns them into an immutable snapshot
// generation.
struct AppearancePreferences {
    ColorAppearance color_appearance = ColorAppearance::System;
    // Custom accent; unset resolves Fluido's indigo. An invalid color is
    // rejected by the resolver, which falls back to the default accent.
    std::optional<Color> accent;
    Density density = Density::Regular;
    // Positive text scale (1.0, 1.25, 1.5, 2.0 are the checked values of
    // DESIGN.txt 12.3; any positive finite scale resolves).
    float text_scale = 1.0F;
    ContrastPreference contrast = ContrastPreference::Standard;
    TransparencyPreference transparency = TransparencyPreference::Standard;
    // Normalized optical appearance strength 0..1 (DESIGN.txt 4.2/7.3);
    // the default 0.55 is Fluido's own baseline.
    float optical_strength = 0.55F;
    MotionPreference motion = MotionPreference::Standard;
    BorderPreference borders = BorderPreference::Standard;
    ActivityState activity = ActivityState::Active;
    LayoutDirection direction = LayoutDirection::Ltr;

    FLUIDO_API bool is_valid() const noexcept;
};

} // namespace fluido
