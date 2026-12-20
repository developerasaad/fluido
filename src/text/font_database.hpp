// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private text domain header: the font database. Fontconfig resolves the
// family chains (ui/mono) and fallback candidates; FreeType opens and
// owns the faces, addressed by checked FontIds. The database is the
// single place faces exist, so shaping, metrics and rasterization share
// one face lifetime (ARCHITECTURE.txt section 6.2).

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <fluido/foundation/error.hpp>
#include <fluido/text/font.hpp>
#include <fluido/text/text_system.hpp>

#include "font_face.hpp"
#include "fontconfig_source.hpp"

namespace fluido::text {

class FontDatabase {
public:
    explicit FontDatabase(const FontPreferences& preferences);

    FontDatabase(const FontDatabase&) = delete;
    FontDatabase& operator=(const FontDatabase&) = delete;

    // The primary face of a style: the ui chain (mono chain for the
    // Monospace role) matched at the semantic weight. The result is
    // cached per (chain, weight class); ids stay valid for the database's
    // lifetime (faces are never evicted).
    [[nodiscard]] Result<FontId> primary_face(bool mono, std::uint16_t weight);

    // Ranked fallback faces for glyph coverage, resolved once from the ui
    // chain. Empty when the environment offers no further candidates.
    const std::vector<FontId>& fallback_faces();

    // Checked lookup; a stale or foreign id returns nullptr.
    FontFace* find(FontId id);

    // Identity string of the resolved default face (family, style, file)
    // for diagnostics and test reporting.
    std::string primary_face_identity(bool mono);

    // FreeType library handle (void* FT_Library) — the database owns it.
    ~FontDatabase();

private:
    [[nodiscard]] Result<FontId> open_face(const FontconfigSource::FacePath& path);

    struct FaceEntry {
        std::unique_ptr<FontFace> face;
        std::string file;
        std::uint32_t generation = 1;
        bool mono = false;
        int weight_class = 0; // Fontconfig weight the entry was matched at
    };

    std::unique_ptr<FontconfigSource> fontconfig_;
    void* ft_library_ = nullptr; // FT_Library, owned

    std::vector<std::unique_ptr<FaceEntry>> slots_;
    // (file, index) -> slot, so repeated resolution shares one face.
    std::unordered_map<std::string, std::uint32_t> file_slots_;

    std::vector<FontId> fallback_ids_;
    bool fallback_resolved_ = false;

    FontPreferences preferences_{};
};

} // namespace fluido::text
