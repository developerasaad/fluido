// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// The demonstration scenes of the headless snapshot pipeline: original
// scenes built from Fluido's public APIs, rendered through the real
// headless host and renderer at deterministic inputs, fixed viewport
// sizes, controlled backgrounds and reproducible animation timing.

#include <string>
#include <vector>

#include <fluido/foundation/geometry.hpp>
#include <fluido/graphics/renderer.hpp>

namespace fluido::capture {

// One validation band: the mean BT.601 luma of a pixel region of the
// capture must fall inside [min_luma, max_luma] (encoded-byte scale).
struct Band {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    double min_luma = 0.0;
    double max_luma = 255.0;
};

// One targeted ink-presence check: the region of the capture must contain
// at least min_hits pixels within tolerance of the expected encoded color.
// The blank-frame and luma rules cannot see a missing draw (a selection
// highlight, a caret stroke, a preedit underline or a panel material)
// when the rest of the scene renders; these checks can.
struct InkCheck {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    Color color{};
    int tolerance = 12;
    std::size_t min_hits = 1;
    const char* label = "";
};

// One capture produced by a scene.
struct SceneCapture {
    std::string stem;      // file name (stem.png)
    std::string scenario;  // manifest description of the scene
    std::string appearance; // "light", "dark", ...
    float scale = 1.0F;    // device scale of the surface
    std::uint32_t animation_step = 0; // 0 = not an animation frame
    CapturedImage image;
    std::vector<Band> bands;
    std::vector<InkCheck> ink_checks;
    // Minimum fraction of pixels that differ from the pure background
    // color (blank-frame detection; > 8/255 per channel counts).
    double min_content_fraction = 0.02;
    // Minimum fraction of pixels with alpha below 250 (premultiplied-
    // alpha validation of a transparent-surface capture; 0 skips).
    double min_transparent_fraction = 0.0;
};

// Runs every scene in order and returns the captures. Rendering failures
// are errors (no silent capture failures).
Result<std::vector<SceneCapture>> run_all_scenes();

} // namespace fluido::capture
