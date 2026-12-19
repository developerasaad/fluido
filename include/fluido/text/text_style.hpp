// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Semantic text roles of DESIGN.txt 5.2. The appearance resolver maps a
// role to its size/weight/line-height metrics; a TextStyle carries the
// resolved values.
enum class TextRole {
    Heading,
    SectionHeading,
    Body,
    Secondary,
    Control,
    Caption,
    Monospace,
};

// Nominal metrics of one text role (DESIGN.txt 5.2; logical units).
// Sizes are the regular-text-scale defaults; the resolved snapshot
// applies the effective text scale. Line heights are minimum nominal
// design values: real font metrics may expand them, never clip them.
struct TextStyleMetrics {
    float size = 14.0F;
    std::uint16_t weight = 400;
    float line_height = 20.0F;

    friend constexpr bool operator==(const TextStyleMetrics& a,
                                    const TextStyleMetrics& b) noexcept {
        return a.size == b.size && a.weight == b.weight &&
               a.line_height == b.line_height;
    }
    friend constexpr bool operator!=(const TextStyleMetrics& a,
                                    const TextStyleMetrics& b) noexcept {
        return !(a == b);
    }
};

// The resolved style of one text draw: a semantic role plus the metrics
// resolved for the effective appearance. Fonts, shaping and rasterization
// belong to the text system phase; this value type is the shared contract
// the appearance domain consumes.
class TextStyle {
public:
    TextStyle() = default;

    constexpr TextStyle(TextRole role, float size, std::uint16_t weight,
                        float line_height) noexcept
        : role_(role), metrics_{size, weight, line_height} {}

    // The nominal role metrics of DESIGN.txt 5.2.
    FLUIDO_API static TextStyleMetrics nominal_metrics(TextRole role) noexcept;

    constexpr TextRole role() const noexcept { return role_; }
    constexpr const TextStyleMetrics& metrics() const noexcept {
        return metrics_;
    }

    // Applies a text scale to the metrics (sizes and line heights scale
    // together; the weight is unchanged). A non-finite or nonpositive scale
    // returns the unscaled metrics.
    constexpr TextStyle scaled(float text_scale) const noexcept {
        const float factor =
            text_scale > 0.0F && text_scale == text_scale ? text_scale : 1.0F;
        return TextStyle(role_, metrics_.size * factor, metrics_.weight,
                          metrics_.line_height * factor);
    }

    friend constexpr bool operator==(const TextStyle& a,
                                     const TextStyle& b) noexcept {
        return a.role_ == b.role_ && a.metrics_ == b.metrics_;
    }
    friend constexpr bool operator!=(const TextStyle& a,
                                      const TextStyle& b) noexcept {
        return !(a == b);
    }

private:
    TextRole role_ = TextRole::Body;
    TextStyleMetrics metrics_{};
};

} // namespace fluido
