// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// FreeType/HarfBuzz seam implementation of the text domain face wrapper.
// The verified contracts (research/linux.txt TEXT-STACK-CONTRACTS):
// FT_Set_Pixel_Sizes(face, 0, px) sets the size; face->size->metrics are
// 26.6 fixed; hb_ft_font_create(face, nullptr) then hb_font_set_scale(f,
// size*64, size*64) makes shaping output 26.6 at that logical size;
// FT_Load_Glyph(RENDER|COLOR) yields a GRAY coverage bitmap (or BGRA for
// color glyphs) with bitmap_left/bitmap_top bearings.

#include "font_face.hpp"

#include <cstring>

#include <ft2build.h>
#include FT_FREETYPE_H
#include <harfbuzz/hb.h>
#include <harfbuzz/hb-ft.h>

namespace fluido::text {

void* create_freetype_library() noexcept {
    FT_Library library = nullptr;
    if (FT_Init_FreeType(&library) != 0) {
        return nullptr;
    }
    return library;
}

void destroy_freetype_library(void* library) noexcept {
    if (library != nullptr) {
        FT_Done_FreeType(reinterpret_cast<FT_Library>(library));
    }
}

struct FontFace::Impl {
    FT_Library library = nullptr; // borrowed: the database owns the library
    FT_Face face = nullptr;
    hb_font_t* hb_font = nullptr;
    std::uint32_t pixel_height = 0;
};

FontFace::FontFace() = default;

std::unique_ptr<FontFace> FontFace::open(void* ft_library,
                                         const std::string& file,
                                         int face_index) {
    if (ft_library == nullptr) {
        return nullptr;
    }
    FT_Face raw = nullptr;
    if (FT_New_Face(reinterpret_cast<FT_Library>(ft_library), file.c_str(),
                    face_index, &raw) != 0 ||
        raw == nullptr) {
        return nullptr;
    }
    auto result = std::unique_ptr<FontFace>(new FontFace());
    result->impl_ = std::make_unique<Impl>();
    result->impl_->library = reinterpret_cast<FT_Library>(ft_library);
    result->impl_->face = raw;
    result->family_ = raw->family_name ? raw->family_name : "";
    result->style_ = raw->style_name ? raw->style_name : "";
    return result;
}

FontFace::~FontFace() {
    if (impl_ == nullptr) {
        return;
    }
    if (impl_->hb_font != nullptr) {
        hb_font_destroy(impl_->hb_font);
    }
    if (impl_->face != nullptr) {
        FT_Done_Face(impl_->face);
    }
}

bool FontFace::has_color() const noexcept {
    return impl_ != nullptr && impl_->face != nullptr &&
           FT_HAS_COLOR(impl_->face) != 0;
}

bool FontFace::set_pixel_height(std::uint32_t pixels) {
    if (impl_ == nullptr || pixels == 0 || pixels > 4096) {
        return false;
    }
    if (impl_->pixel_height == pixels) {
        return true;
    }
    if (FT_Set_Pixel_Sizes(impl_->face, 0, static_cast<FT_UInt>(pixels)) != 0) {
        return false;
    }
    // The HarfBuzz font must follow the face's size change to re-cache its
    // metrics-derived data.
    if (impl_->hb_font == nullptr) {
        impl_->hb_font = hb_ft_font_create(impl_->face, nullptr);
        if (impl_->hb_font == nullptr) {
            return false;
        }
    } else {
        hb_ft_font_changed(impl_->hb_font);
    }
    impl_->pixel_height = pixels;
    return true;
}

void* FontFace::hb_font_handle() noexcept {
    return impl_ != nullptr ? impl_->hb_font : nullptr;
}

std::uint32_t FontFace::pixel_height() const noexcept {
    return impl_ != nullptr ? impl_->pixel_height : 0;
}

FaceMetrics FontFace::metrics() const {
    FaceMetrics result{};
    if (impl_ == nullptr || impl_->face == nullptr) {
        return result;
    }
    const FT_Size_Metrics& m = impl_->face->size->metrics;
    result.ascender = m.ascender;
    result.descender = m.descender;
    result.height = m.height;
    result.max_advance = m.max_advance;
    return result;
}

std::uint32_t FontFace::glyph_of(char32_t code_point) {
    if (impl_ == nullptr || impl_->face == nullptr ||
        impl_->pixel_height == 0) {
        return 0;
    }
    const FT_UInt glyph = FT_Get_Char_Index(
        impl_->face, static_cast<FT_ULong>(code_point));
    return glyph;
}

bool FontFace::rasterize(std::uint32_t glyph, GlyphRaster& raster) {
    if (impl_ == nullptr || impl_->face == nullptr ||
        impl_->pixel_height == 0) {
        return false;
    }
    const FT_Error error =
        FT_Load_Glyph(impl_->face, static_cast<FT_UInt>(glyph),
                      FT_LOAD_RENDER | FT_LOAD_COLOR);
    if (error != 0) {
        return false;
    }
    const FT_GlyphSlot slot = impl_->face->glyph;
    const FT_Bitmap& bitmap = slot->bitmap;
    raster.extent = PixelSize{bitmap.width, bitmap.rows};
    raster.bearing_x_px = static_cast<float>(slot->bitmap_left);
    // FreeType reports the bearing up from the baseline; the layout's
    // logical space is y-down, so the raster consumer negates it. Reported
    // here unchanged as FreeType defines it.
    raster.bearing_y_px = static_cast<float>(slot->bitmap_top);
    const std::size_t bytes =
        static_cast<std::size_t>(bitmap.width) * bitmap.rows * 4;
    raster.bytes.assign(bytes, std::byte{0});
    if (bitmap.buffer == nullptr || bytes == 0) {
        return true; // blank glyph (space): valid, zero-extent coverage
    }
    switch (bitmap.pixel_mode) {
    case FT_PIXEL_MODE_GRAY: {
        for (std::uint32_t row = 0; row < bitmap.rows; ++row) {
            const unsigned char* src = bitmap.buffer + row * bitmap.pitch;
            std::byte* dst = raster.bytes.data() +
                             static_cast<std::size_t>(row) * bitmap.width * 4;
            for (std::uint32_t x = 0; x < bitmap.width; ++x) {
                const unsigned char coverage = src[x];
                dst[x * 4 + 0] = std::byte{coverage};
                dst[x * 4 + 1] = std::byte{coverage};
                dst[x * 4 + 2] = std::byte{coverage};
                dst[x * 4 + 3] = std::byte{coverage};
            }
        }
        return true;
    }
    case FT_PIXEL_MODE_BGRA: {
        // FreeType stores color bitmaps BGRA, straight alpha. Convert to
        // premultiplied RGBA.
        for (std::uint32_t row = 0; row < bitmap.rows; ++row) {
            const unsigned char* src = bitmap.buffer + row * bitmap.pitch;
            std::byte* dst = raster.bytes.data() +
                             static_cast<std::size_t>(row) * bitmap.width * 4;
            for (std::uint32_t x = 0; x < bitmap.width; ++x) {
                const unsigned char b = src[x * 4 + 0];
                const unsigned char g = src[x * 4 + 1];
                const unsigned char r = src[x * 4 + 2];
                const unsigned char a = src[x * 4 + 3];
                dst[x * 4 + 0] = std::byte{static_cast<unsigned char>(
                    (r * a + 127) / 255)};
                dst[x * 4 + 1] = std::byte{static_cast<unsigned char>(
                    (g * a + 127) / 255)};
                dst[x * 4 + 2] = std::byte{static_cast<unsigned char>(
                    (b * a + 127) / 255)};
                dst[x * 4 + 3] = std::byte{a};
            }
        }
        return true;
    }
    default:
        // Mono bitmaps and other modes are not produced by this pipeline.
        raster.extent = PixelSize{0, 0};
        raster.bytes.clear();
        return false;
    }
}

} // namespace fluido::text
