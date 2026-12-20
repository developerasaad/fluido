// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private text domain header: one FreeType face and its HarfBuzz font
// (the FreeType/HarfBuzz seam of the text domain). The database owns
// faces by (file, index); the layout and rasterizer ask a face for
// metrics, glyph coverage and rasterization at one pixel size at a time.
// A face's pixel size is switchable state: the owner thread sets it
// before each query; nothing here is thread-safe.

#include <cstdint>
#include <memory>
#include <string>

#include <fluido/text/font.hpp>

namespace fluido::text {

// The FreeType library handle (opaque FT_Library), created and released by
// the font_face seam; the font database owns it without touching the C
// headers.
void* create_freetype_library() noexcept;
void destroy_freetype_library(void* library) noexcept;

class Shaper;

// Metrics of one face at the currently set pixel height, in FreeType's
// 26.6 fixed pixel representation (divide by 64 for pixels).
struct FaceMetrics {
    long ascender = 0;
    long descender = 0;
    long height = 0;
    long max_advance = 0;
};

class FontFace {
public:
    // Opens the face from the file at `file`; a failed open returns
    // nullptr. The face starts with no pixel size set.
    static std::unique_ptr<FontFace> open(void* ft_library,
                                          const std::string& file,
                                          int face_index);
    ~FontFace();

    FontFace(const FontFace&) = delete;
    FontFace& operator=(const FontFace&) = delete;

    const std::string& family() const noexcept { return family_; }
    const std::string& style() const noexcept { return style_; }
    bool has_color() const noexcept;

    // Sets the pixel height used by later queries; returns false when
    // FreeType rejects the size. Re-setting the same size is free.
    bool set_pixel_height(std::uint32_t pixels);

    FaceMetrics metrics() const;

    // Nominal glyph of a code point in this face (0 = not covered).
    std::uint32_t glyph_of(char32_t code_point);

    // Rasterizes one glyph at the current pixel height into `raster`:
    // premultiplied RGBA texels for color glyphs, replicated coverage for
    // grayscale, with the bearing relative to the pen. Returns false when
    // FreeType rejects the load.
    bool rasterize(std::uint32_t glyph, GlyphRaster& raster);

    // The HarfBuzz font of the face (opaque hb_font_t*), for the shaper
    // seam; null before a pixel height is set.
    void* hb_font_handle() noexcept;
    std::uint32_t pixel_height() const noexcept;

private:
    FontFace();

    struct Impl;
    std::unique_ptr<Impl> impl_;

    std::string family_;
    std::string style_;
};

} // namespace fluido::text
