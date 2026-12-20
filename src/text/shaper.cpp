// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// HarfBuzz seam implementation. Verified contracts
// (research/linux.txt TEXT-STACK-CONTRACTS): positions come back in 26.6
// fixed at the font's scale; the face's pixel height P approximates the
// logical size, and every 26.6 value converts to logical units by
// (value/64) * (size_lu/P) so fractional logical sizes stay proportional.

#include "shaper.hpp"

#include "font_face.hpp"

#include <harfbuzz/hb.h>

namespace fluido::text {

namespace {

double to_logical(std::int32_t fixed, double units_per_px) noexcept {
    return static_cast<double>(fixed) / 64.0 * units_per_px;
}

} // namespace

Result<std::vector<ShapedGlyph>> Shaper::shape(FontFace& face,
                                               std::string_view bytes,
                                               float size_lu, bool rtl) {
    if (bytes.empty()) {
        return std::vector<ShapedGlyph>{};
    }
    if (!(size_lu > 0.0F) || !std::isfinite(size_lu)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Shaper::shape: font size must be positive and finite"));
    }
    hb_font_t* font = static_cast<hb_font_t*>(face.hb_font_handle());
    const std::uint32_t pixel_height = face.pixel_height();
    if (font == nullptr || pixel_height == 0) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Shaper::shape: face has no pixel height set"));
    }
    const double units_per_px =
        static_cast<double>(size_lu) / static_cast<double>(pixel_height);

    hb_buffer_t* buffer = hb_buffer_create();
    if (buffer == nullptr) {
        return std::unexpected(Error(ErrorCode::OutOfMemory, "hb_buffer_create"));
    }
    hb_buffer_add_utf8(buffer, bytes.data(), static_cast<int>(bytes.size()), 0,
                       static_cast<int>(bytes.size()));
    hb_buffer_set_direction(buffer,
                            rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    hb_buffer_guess_segment_properties(buffer);
    hb_shape(font, buffer, nullptr, 0);

    unsigned int count = 0;
    hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buffer, &count);
    hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buffer, &count);
    std::vector<ShapedGlyph> glyphs;
    glyphs.reserve(count);
    for (unsigned int i = 0; i < count; ++i) {
        ShapedGlyph glyph;
        glyph.glyph = infos[i].codepoint;
        glyph.cluster = infos[i].cluster;
        glyph.advance = to_logical(positions[i].x_advance, units_per_px);
        glyph.x_offset = to_logical(positions[i].x_offset, units_per_px);
        // HarfBuzz y offsets are positive upward; Fluido's logical space is
        // y-down.
        glyph.y_offset = -to_logical(positions[i].y_offset, units_per_px);
        glyphs.push_back(glyph);
    }
    hb_buffer_destroy(buffer);
    return glyphs;
}

} // namespace fluido::text
