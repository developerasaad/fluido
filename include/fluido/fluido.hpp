// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Convenience umbrella for consumers: the public contracts implemented by
// the current library build. It contains no implementation of its own and
// pulls in no native GPU, windowing or text-stack dependency.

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

#include <fluido/text/text_style.hpp>

#include <fluido/appearance/appearance.hpp>
#include <fluido/appearance/preferences.hpp>

#include <fluido/graphics/image.hpp>
#include <fluido/graphics/material.hpp>
#include <fluido/graphics/painter.hpp>
#include <fluido/graphics/path.hpp>
#include <fluido/graphics/render_frame.hpp>
#include <fluido/graphics/renderer.hpp>
#include <fluido/graphics/shape.hpp>
