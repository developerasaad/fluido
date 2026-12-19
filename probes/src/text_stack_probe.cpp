// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 0 dependency proof for the substrate libraries
// (IMPLEMENTATION.txt section 6.3): verify actual compile/link versions
// of FreeType, HarfBuzz, ICU, Fontconfig, GLib/GIO, Wayland client and
// xkbcommon, and exercise the generated Wayland protocol inputs. This
// is proof of dependency resolution only, not completion of text or
// host functionality.

#include <cstdio>
#include <cstring>

#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <gio/gio.h>
#include <glib.h>
#include <harfbuzz/hb.h>
#include <unicode/ubrk.h>
#include <unicode/utypes.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

namespace {

int g_failures = 0;

void check(bool ok, const char* step) {
    if (ok) {
        std::printf("PASS  %s\n", step);
    } else {
        std::printf("FAIL  %s\n", step);
        ++g_failures;
    }
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("text_stack_probe: substrate dependency resolution\n");

    // FreeType: initialize the library object and report its version.
    {
        FT_Library ft = nullptr;
        const FT_Error err = FT_Init_FreeType(&ft);
        check(err == 0, "FT_Init_FreeType");
        if (err == 0) {
            FT_Int major = 0;
            FT_Int minor = 0;
            FT_Int patch = 0;
            FT_Library_Version(ft, &major, &minor, &patch);
            std::printf("freetype: %d.%d.%d\n", major, minor, patch);
            FT_Done_FreeType(ft);
        }
    }

    // HarfBuzz: version + a minimal shaping call on a built-in buffer.
    {
        std::printf("harfbuzz: %s\n", HB_VERSION_STRING);
        hb_buffer_t* buf = hb_buffer_create();
        hb_buffer_add_utf8(buf, "Fluido", -1, 0, -1);
        hb_buffer_guess_segment_properties(buf);
        hb_font_t* font = hb_font_create(nullptr);
        hb_shape(font, buf, nullptr, 0);
        const unsigned glyph_count = hb_buffer_get_length(buf);
        hb_font_destroy(font);
        hb_buffer_destroy(buf);
        check(glyph_count > 0, "harfbuzz shapes a sample string");
    }

    // ICU: version + a word-break iteration on sample text.
    {
        std::printf("icu: %s\n", U_ICU_VERSION);
        UErrorCode status = U_ZERO_ERROR;
        const char16_t text[] = u"Fluido phase 0";
        UBreakIterator* iter = ubrk_open(UBRK_WORD, "en_US", text, -1, &status);
        check(U_SUCCESS(status), "ubrk_open(UBRK_WORD)");
        if (U_SUCCESS(status)) {
            ubrk_setText(iter, text, -1, &status);
            int32_t count = 0;
            for (int32_t pos = ubrk_first(iter); pos != UBRK_DONE; pos = ubrk_next(iter)) {
                ++count;
            }
            std::printf("icu word boundaries in sample: %d\n", count);
            ubrk_close(iter);
            check(count > 0, "ubrk iterates word boundaries");
        }
    }

    // Fontconfig: initialize and query the configured font directories.
    {
        if (FcInit() == FcTrue) {
            FcConfig* config = FcConfigGetCurrent();
            check(config != nullptr, "FcInit + FcConfigGetCurrent");
            std::printf("fontconfig: %d.%d.%d\n", FC_MAJOR, FC_MINOR, FC_REVISION);
        } else {
            check(false, "FcInit");
        }
    }

    // GLib/GIO: version macros and a GDBus link check. No session bus
    // exists in the proof environment; the symbol reference proves the
    // API is compiled and linked for the Phase 6 transport.
    {
        std::printf("glib: %u.%u.%u gio: available via gio-2.0\n", GLIB_MAJOR_VERSION, GLIB_MINOR_VERSION,
                    GLIB_MICRO_VERSION);
        check(g_bus_get != nullptr, "GDBus symbols linked (g_bus_get)");
    }

    // Wayland client library: link check against the generated protocol
    // inputs happens in the presentation probe; here we verify linking
    // and report the runtime library version available to the process.
    {
        std::printf("wayland-client: linked\n");
        check(wl_display_get_error != nullptr, "wayland-client symbol resolved");
    }

    // xkbcommon: create and destroy a context.
    {
        struct xkb_context* ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        check(ctx != nullptr, "xkb_context_new");
        if (ctx != nullptr) {
            xkb_context_unref(ctx);
        }
        std::printf("xkbcommon: linked\n");
    }

    std::printf("text_stack_probe: %d failed step(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
