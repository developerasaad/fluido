// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private text domain header: HarfBuzz shaping of one UTF-8 segment
// (the seam declaration; shaper.cpp holds the C API usage). The face must
// be set to the segment's pixel height before shaping.

#include <cstdint>
#include <string_view>
#include <vector>

#include <fluido/foundation/error.hpp>

namespace fluido::text {

class FontFace;

// One shaped glyph of a segment: the glyph id, the byte offset of its
// cluster within the segment's source slice, and the 26.6-derived offsets
// and advance converted to logical units.
struct ShapedGlyph {
    std::uint32_t glyph = 0;
    std::uint32_t cluster = 0;
    double advance = 0.0;
    double x_offset = 0.0;
    double y_offset = 0.0;
};

class Shaper {
public:
    // Shapes the UTF-8 slice `bytes` (a well-formed substring of the
    // layout's text) in one direction with the face's HarfBuzz font.
    // `size_lu` is the logical font size; the face must have been set to
    // the matching pixel height (see FontFace::set_pixel_height) — the
    // positions convert from the face's pixel metrics to logical units.
    // Clusters are offsets into `bytes`; the caller maps them to absolute
    // byte positions. An empty slice returns an empty vector.
    static Result<std::vector<ShapedGlyph>> shape(FontFace& face,
                                                  std::string_view bytes,
                                                  float size_lu, bool rtl);
};

} // namespace fluido::text
