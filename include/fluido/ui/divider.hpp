// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <fluido/ui/view.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// A decorative separator (DESIGN.txt section 6.4): a one-logical-unit
// rule whose color comes from the semantic separator role. Its layout
// slot is the full available cross extent with a fixed 1 LU thickness.
class FLUIDO_API Divider : public View {
public:
    FLUIDO_API explicit Divider(Axis axis);

    FLUIDO_API Axis axis() const noexcept;

protected:
    FLUIDO_API Size measure(const Constraints& constraints,
                           const LayoutContext& context) override;
    FLUIDO_API void paint(Painter& painter,
                          const PaintContext& context) const override;

private:
    Axis axis_ = Axis::Horizontal;
};

} // namespace fluido
