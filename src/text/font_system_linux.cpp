// Font discovery on Linux through fontconfig, mirroring fontdb's
// fontconfig backend: all faces with their families, weights and flags.

#include "font_system.hpp"

#include <fontconfig/fontconfig.h>

#include <cstring>

namespace fluido::text {

namespace {

std::uint16_t weight_from_fc(FcPattern* pattern) {
    int weight = FC_WEIGHT_REGULAR;
    if (FcPatternGetInteger(pattern, FC_WEIGHT, 0, &weight) == FcResultMatch) {
        if (weight <= FC_WEIGHT_THIN) return 100;
        if (weight <= FC_WEIGHT_EXTRALIGHT) return 200;
        if (weight <= FC_WEIGHT_LIGHT) return 300;
        if (weight <= FC_WEIGHT_BOOK) return 350;
        if (weight <= FC_WEIGHT_REGULAR) return 400;
        if (weight <= FC_WEIGHT_MEDIUM) return 500;
        if (weight <= FC_WEIGHT_DEMIBOLD) return 600;
        if (weight <= FC_WEIGHT_BOLD) return 700;
        if (weight <= FC_WEIGHT_EXTRABOLD) return 800;
        return 900;
    }
    return 400;
}

}  // namespace

void discover_system_fonts(std::vector<FaceInfo>& faces, std::uint32_t& next_id) {
    if (!FcInit()) return;
    FcConfig* config = FcConfigGetCurrent();
    FcConfigSetCurrent(config);
    FcObjectSet* object_set = FcObjectSetBuild(FC_FILE, FC_INDEX, FC_FAMILY, FC_STYLE, FC_WEIGHT, FC_SPACING, FC_FONTFORMAT, nullptr);
    FcPattern* pattern = FcPatternCreate();
    FcFontSet* set = FcFontList(config, pattern, object_set);
    FcObjectSetDestroy(object_set);
    FcPatternDestroy(pattern);
    if (!set) {
        FcFini();
        return;
    }
    for (int i = 0; i < set->nfont; ++i) {
        FcPattern* font = set->fonts[i];
        FcChar8* file = nullptr;
        if (FcPatternGetString(font, FC_FILE, 0, &file) != FcResultMatch) continue;
        // Skip bitmap formats; FreeType cannot use them for outline glyphs.
        FcChar8* format = nullptr;
        if (FcPatternGetString(font, FC_FONTFORMAT, 0, &format) == FcResultMatch) {
            if (std::strcmp(reinterpret_cast<const char*>(format), "TrueType") != 0
                && std::strcmp(reinterpret_cast<const char*>(format), "CFF") != 0) {
                continue;
            }
        }
        FaceInfo info;
        info.path = reinterpret_cast<const char*>(file);
        int index = 0;
        if (FcPatternGetInteger(font, FC_INDEX, 0, &index) == FcResultMatch) {
            info.index = static_cast<std::uint32_t>(index);
        }
        // All localized family names, primary first.
        FcChar8* family = nullptr;
        for (int f = 0; FcPatternGetString(font, FC_FAMILY, f, &family) == FcResultMatch; ++f) {
            std::string name(reinterpret_cast<const char*>(family));
            if (std::none_of(
                    info.families.begin(), info.families.end(), [&](const std::string& existing) {
                        return existing == name;
                    })) {
                info.families.push_back(std::move(name));
            }
        }
        FcChar8* style = nullptr;
        if (FcPatternGetString(font, FC_STYLE, 0, &style) == FcResultMatch) {
            info.families.emplace_back(reinterpret_cast<const char*>(style));
        }
        info.weight = weight_from_fc(font);
        int spacing = FC_PROPORTIONAL;
        if (FcPatternGetInteger(font, FC_SPACING, 0, &spacing) == FcResultMatch) {
            info.monospaced = spacing >= FC_MONO;
        }
        // Emoji detection matches cosmic-text's postscript-name check.
        const std::string primary = info.families.empty() ? "" : info.families.front();
        info.emoji = primary.find("Emoji") != std::string::npos;
        info.id = next_id++;
        faces.push_back(std::move(info));
    }
    FcFontSetDestroy(set);
    FcFini();
}

}  // namespace fluido::text
