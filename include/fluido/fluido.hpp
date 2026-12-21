// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Convenience umbrella for consumers: the public contracts implemented by
// the current library build. It contains no implementation of its own and
// exposes no native GPU, windowing or text-stack type (the substrate
// headers stay private to the library).

#include <fluido/version.hpp>

#include <fluido/foundation/color.hpp>
#include <fluido/foundation/error.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/foundation/time.hpp>
#include <fluido/foundation/transform.hpp>

#include <fluido/animation/animation.hpp>
#include <fluido/animation/curve.hpp>
#include <fluido/animation/spring.hpp>

#include <fluido/input/command.hpp>
#include <fluido/input/event.hpp>

#include <fluido/text/font.hpp>
#include <fluido/text/text_buffer.hpp>
#include <fluido/text/text_layout.hpp>
#include <fluido/text/text_style.hpp>
#include <fluido/text/text_system.hpp>

#include <fluido/accessibility/semantics.hpp>

#include <fluido/appearance/appearance.hpp>
#include <fluido/appearance/preferences.hpp>

#include <fluido/graphics/image.hpp>
#include <fluido/graphics/material.hpp>
#include <fluido/graphics/painter.hpp>
#include <fluido/graphics/path.hpp>
#include <fluido/graphics/render_frame.hpp>
#include <fluido/graphics/renderer.hpp>
#include <fluido/graphics/shape.hpp>

#include <fluido/ui/container.hpp>
#include <fluido/ui/divider.hpp>
#include <fluido/ui/event_context.hpp>
#include <fluido/ui/label.hpp>
#include <fluido/ui/layout.hpp>
#include <fluido/ui/overlay.hpp>
#include <fluido/ui/panel.hpp>
#include <fluido/ui/stack.hpp>
#include <fluido/ui/view.hpp>

#include <fluido/runtime/frame.hpp>
#include <fluido/runtime/headless.hpp>
#include <fluido/runtime/runtime.hpp>
#include <fluido/runtime/surface.hpp>
#include <fluido/application/application.hpp>
#include <fluido/application/panel_surface.hpp>
#include <fluido/application/popup.hpp>
#include <fluido/application/window.hpp>
