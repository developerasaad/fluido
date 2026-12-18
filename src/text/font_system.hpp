// Font database and shaping services: FreeType face loading, family
// matching and fallback iteration, mirroring fontdb + cosmic-text's
// FontFallbackIter for the faces rust-glass actually selects.

#pragma once

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>

namespace fluido::text {

struct FaceInfo {
    std::uint32_t id = 0;
    std::string path;
    std::uint32_t index = 0;
    /// Family names in priority order (the first is the primary name).
    std::vector<std::string> families;
    std::uint16_t weight = 400;
    bool monospaced = false;
};

/// A loaded face: FreeType face plus an HarfBuzz font shaping at em scale.
struct Face {
    FT_Face ft = nullptr;
    hb_font_t* hb = nullptr;
    hb_face_t* hb_face = nullptr;
    /// Em fraction ascent/descent, as cosmic-text stores per glyph.
    float ascent = 0.0f;
    float descent = 0.0f;
    std::uint16_t weight = 400;
    bool monospaced = false;

    ~Face();
};

/// Weight-ordered candidate for fallback iteration.
struct MatchKey {
    std::uint32_t weight_diff = 0;
    bool variable_match = false;
    std::uint32_t id = 0;
};

/// The font database: discovery is per platform, loading through FreeType.
class FontDatabase {
  public:
    FontDatabase();
    ~FontDatabase();

    /// Discovers the system fonts: the font directories of the platform,
    /// scanned and parsed the way fontdb does it.
    void load_system_fonts();

    /// Loads a font from memory; its family becomes available by name.
    void load_font_data(std::vector<std::uint8_t> bytes);

    /// Whether any family name of the face equals `family`.
    bool face_has_family(std::uint32_t id, std::string_view family) const;

    /// Best face for a query in the fontdb sense: exact family, then
    /// closest weight.
    std::uint32_t query(std::string_view family, std::uint16_t weight) const;

    /// All faces as match keys, sorted the way cosmic-text sorts them.
    const std::vector<MatchKey>& match_keys(std::string_view family, std::uint16_t weight) const;

    /// Loads (and caches) the Face for an id.
    Face* face(std::uint32_t id);

    /// Face info, or null.
    const FaceInfo* info(std::uint32_t id) const;

    /// Does the face's charmap contain `cp`?
    bool face_has_codepoint(std::uint32_t id, std::uint32_t cp);

    /// Primary family name of a face.
    std::string_view face_name(std::uint32_t id) const;

    /// Platform fallback lists (cosmic-text's PlatformFallback).
    static const std::vector<std::string_view>& common_fallback();
    static const std::vector<std::string_view>& script_fallback(std::uint32_t script_tag);

  private:
    struct Cache;
    std::unique_ptr<Cache> cache_;
};

/// Unicode script of a codepoint (subset view of UAX #24 through ICU-style
/// tags, enough to drive the fallback lists).
std::uint32_t script_of(std::uint32_t cp);

/// Platform discovery entry points: they fill `faces` with the fonts of the
/// platform's directories, in fontdb's order.
void discover_system_fonts(std::vector<FaceInfo>& faces, std::uint32_t& next_id);

/// Walks `dir` and its subdirectories for ttf, ttc, otf and otc files and
/// parses every face from the font's own tables, like fontdb's
/// `load_fonts_dir_impl`. Symlinked directories resolve once through the
/// shared `seen` set.
void scan_font_directory(
    const std::string& dir, std::vector<FaceInfo>& faces, std::uint32_t& next_id,
    std::set<std::string>& seen);

}  // namespace fluido::text
