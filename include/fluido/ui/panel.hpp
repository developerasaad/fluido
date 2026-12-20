// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <memory>

#include <fluido/appearance/appearance.hpp>
#include <fluido/ui/container.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// A content surface (ARCHITECTURE.txt section 5.4): one optional owned
// content view on a functional surface-role background. The panel paints
// the role's material recipe and measures its content plus padding.
class FLUIDO_API Panel : public Container {
public:
    FLUIDO_API Panel();

    FLUIDO_API void set_surface_role(SurfaceRole role);
    FLUIDO_API SurfaceRole surface_role() const noexcept;

protected:
    FLUIDO_API Size measure(const Constraints& constraints,
                           const LayoutContext& context) override;
    FLUIDO_API void arrange(const Rect& rect,
                           const LayoutContext& context) override;
    FLUIDO_API void paint(Painter& painter,
                          const PaintContext& context) const override;

private:
    SurfaceRole role_ = SurfaceRole::Content;
};

} // namespace fluido
