// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private appearance domain header: the canonical token tables of
// DESIGN.txt sections 4.3, 5.2, 6.2, 6.3 and 6.4. One table per
// appearance; the snapshot resolver copies the selected variant.

#include <fluido/appearance/appearance.hpp>

namespace fluido::appearance {

// The authored palette of one color appearance (DESIGN.txt 4.3). Values
// are the authored sRGB bytes decoded to the internal linear premul
// convention exactly once here.
[[nodiscard]] const ColorRoles& palette(bool dark) noexcept;

// Density metrics of one density level (DESIGN.txt 6.3).
[[nodiscard]] DensityMetrics density_metrics(Density density) noexcept;

// The shape radii and the spacing token family (single tables,
// appearance-independent).
[[nodiscard]] const ShapeRadii& shape_radii() noexcept;
[[nodiscard]] const SpacingTokens& spacing_tokens() noexcept;

// Linear-light mix helper used for the derived accent hover/pressed tones
// (DESIGN.txt 4.3's original mix weights).
[[nodiscard]] Color mix_linear(const Color& from, const Color& to,
                               float weight) noexcept;

} // namespace fluido::appearance
