// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Fontconfig seam of the text domain. Matches family chains and semantic
// weights through FcFontMatch/FcFontSort and reports concrete face paths;
// FreeType opening stays with the font database. Verified contracts in
// research/linux.txt TEXT-STACK-CONTRACTS.

#include <fontconfig/fontconfig.h>

#include <cstdlib>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <fluido/foundation/error.hpp>

#include "fontconfig_source.hpp"

namespace fluido::text {

namespace {

// The CSS-like semantic weights of DESIGN.txt 5.2 mapped onto Fontconfig's
// fixed weight scale (installed header values).
int fontconfig_weight(std::uint16_t weight) {
    struct Point {
        std::uint16_t css;
        int fc;
    };
    static constexpr Point kPoints[] = {
        {100, FC_WEIGHT_THIN},   {200, FC_WEIGHT_EXTRALIGHT},
        {300, FC_WEIGHT_LIGHT},  {400, FC_WEIGHT_REGULAR},
        {500, FC_WEIGHT_MEDIUM}, {600, FC_WEIGHT_DEMIBOLD},
        {700, FC_WEIGHT_BOLD},   {800, FC_WEIGHT_EXTRABOLD},
        {900, FC_WEIGHT_BLACK},
    };
    int best = FC_WEIGHT_REGULAR;
    int best_distance = 1 << 20;
    for (const Point& point : kPoints) {
        const int distance =
            std::abs(static_cast<int>(weight) - static_cast<int>(point.css));
        if (distance < best_distance) {
            best_distance = distance;
            best = point.fc;
        }
    }
    return best;
}

void add_family_chain(FcPattern* pattern, std::string_view families) {
    // Comma-separated chain: each family is a fallback candidate in the
    // same pattern, the Fontconfig substitution model for preferred chains.
    std::size_t start = 0;
    while (start <= families.size()) {
        std::size_t comma = families.find(',', start);
        std::string_view family;
        if (comma == std::string_view::npos) {
            family = families.substr(start);
            start = families.size() + 1;
        } else {
            family = families.substr(start, comma - start);
            start = comma + 1;
        }
        while (!family.empty() &&
               (family.front() == ' ' || family.front() == '\t')) {
            family.remove_prefix(1);
        }
        while (!family.empty() &&
               (family.back() == ' ' || family.back() == '\t')) {
            family.remove_suffix(1);
        }
        if (!family.empty()) {
            FcPatternAddString(pattern, FC_FAMILY,
                                reinterpret_cast<const FcChar8*>(family.data()));
        }
    }
}

} // namespace

struct FontconfigSource::Impl {
    FcConfig* config = nullptr;
};

FontconfigSource::FontconfigSource() = default;

FontconfigSource::~FontconfigSource() {
    // FcConfig is owned by fontconfig's global state after FcInit; no
    // per-instance teardown beyond the handle going away.
}

void finalize_process_fonts() {
    // The embedding process owns the global font state's lifetime:
    // FcFini releases it (idempotent across the zero-initialized
    // instance); safe only after the last FontconfigSource is gone.
    FcFini();
}

Result<std::unique_ptr<FontconfigSource>> FontconfigSource::create() {
    if (FcInit() != FcTrue) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "FontconfigSource::create: FcInit failed (no font system)"));
    }
    auto result = std::unique_ptr<FontconfigSource>(
        new FontconfigSource());
    result->impl_ = std::make_unique<Impl>();
    result->impl_->config = FcConfigGetCurrent();
    if (result->impl_->config == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "FontconfigSource::create: no current FcConfig"));
    }
    return result;
}

Result<FontconfigSource::FacePath> FontconfigSource::best_match(
    std::string_view families, std::uint16_t weight) {
    FcPattern* pattern = FcPatternCreate();
    if (pattern == nullptr) {
        return std::unexpected(Error(ErrorCode::OutOfMemory,
                                     "FcPatternCreate"));
    }
    add_family_chain(pattern, families);
    FcPatternAddInteger(pattern, FC_WEIGHT, fontconfig_weight(weight));
    FcPatternAddInteger(pattern, FC_SLANT, FC_SLANT_ROMAN);
    FcConfigSubstitute(impl_->config, pattern, FcMatchPattern);
    FcDefaultSubstitute(pattern);
    FcResult match_result = FcResultNoMatch;
    FcPattern* match = FcFontMatch(impl_->config, pattern, &match_result);
    FcPatternDestroy(pattern);
    if (match == nullptr || match_result != FcResultMatch) {
        if (match != nullptr) {
            FcPatternDestroy(match);
        }
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "FontconfigSource: no font matches family chain and weight"));
    }
    FacePath path = face_path_of(match);
    FcPatternDestroy(match);
    if (path.file.empty()) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "FontconfigSource: matched pattern carries no file"));
    }
    return path;
}

Result<std::vector<FontconfigSource::FacePath>> FontconfigSource::sorted_matches(
    std::string_view families, std::uint16_t weight) {
    FcPattern* pattern = FcPatternCreate();
    if (pattern == nullptr) {
        return std::unexpected(Error(ErrorCode::OutOfMemory,
                                     "FcPatternCreate"));
    }
    add_family_chain(pattern, families);
    FcPatternAddInteger(pattern, FC_WEIGHT, fontconfig_weight(weight));
    FcPatternAddInteger(pattern, FC_SLANT, FC_SLANT_ROMAN);
    FcConfigSubstitute(impl_->config, pattern, FcMatchPattern);
    FcDefaultSubstitute(pattern);
    FcResult match_result = FcResultNoMatch;
    FcFontSet* set = FcFontSort(impl_->config, pattern, FcTrue, nullptr,
                                &match_result);
    FcPatternDestroy(pattern);
    std::vector<FacePath> paths;
    if (set != nullptr && match_result == FcResultMatch) {
        paths.reserve(static_cast<std::size_t>(set->nfont));
        for (int i = 0; i < set->nfont; ++i) {
            FacePath path = face_path_of(set->fonts[i]);
            if (!path.file.empty()) {
                paths.push_back(std::move(path));
            }
        }
    }
    if (set != nullptr) {
        FcFontSetDestroy(set);
    }
    if (paths.empty()) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "FontconfigSource: no sorted candidates for the pattern"));
    }
    return paths;
}

FontconfigSource::FacePath FontconfigSource::face_path_of(void* pattern) {
    FacePath path;
    FcPattern* fc_pattern = reinterpret_cast<FcPattern*>(pattern);
    FcChar8* file = nullptr;
    int index = 0;
    FcChar8* family = nullptr;
    FcChar8* style = nullptr;
    int weight = FC_WEIGHT_REGULAR;
    if (FcPatternGetString(fc_pattern, FC_FILE, 0, &file) == FcResultMatch &&
        FcPatternGetInteger(fc_pattern, FC_INDEX, 0, &index) == FcResultMatch) {
        path.file = reinterpret_cast<const char*>(file);
        path.index = index;
    }
    if (FcPatternGetString(fc_pattern, FC_FAMILY, 0, &family) == FcResultMatch) {
        path.family = reinterpret_cast<const char*>(family);
    }
    if (FcPatternGetString(fc_pattern, FC_STYLE, 0, &style) == FcResultMatch) {
        path.style = reinterpret_cast<const char*>(style);
    }
    if (FcPatternGetInteger(fc_pattern, FC_WEIGHT, 0, &weight) == FcResultMatch) {
        path.weight = weight;
    }
    return path;
}

} // namespace fluido::text
