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

// The overlay: every child is arranged within the overlay's full content
// area, each positioned by its own LayoutProperties alignment; later
// children paint above earlier ones (no z values).
FLUIDO_API class Overlay : public Container {
public:
    FLUIDO_API Overlay();

protected:
    FLUIDO_API Size measure(const Constraints& constraints,
                           const LayoutContext& context) override;
    FLUIDO_API void arrange(const Rect& rect,
                           const LayoutContext& context) override;
    FLUIDO_API void paint(Painter& painter,
                          const PaintContext& context) const override;
};

} // namespace fluido
