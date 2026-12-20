// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <fluido/ui/container.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// The linear stack (ARCHITECTURE.txt section 4.2): spacing, padding,
// main/cross alignment, flex distribution of remaining space and clipped
// overflow. Start/end are semantic: the effective direction (RTL) maps
// start to the trailing edge.
class FLUIDO_API Stack : public Container {
public:
    FLUIDO_API explicit Stack(Axis axis);

    FLUIDO_API void set_spacing(float spacing);
    FLUIDO_API void set_padding(Insets padding);
    FLUIDO_API Axis axis() const noexcept;
    FLUIDO_API float spacing() const noexcept;
    FLUIDO_API const Insets& padding() const noexcept;

protected:
    FLUIDO_API Size measure(const Constraints& constraints,
                           const LayoutContext& context) override;
    FLUIDO_API void arrange(const Rect& rect,
                           const LayoutContext& context) override;
    FLUIDO_API void paint(Painter& painter,
                          const PaintContext& context) const override;

private:
    Axis axis_ = Axis::Vertical;
    float spacing_ = 0.0F;
    Insets padding_{};
};

} // namespace fluido
