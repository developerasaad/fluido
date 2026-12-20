// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "font_database.hpp"

namespace fluido::text {

namespace {

constexpr std::size_t kMaxFallbackFaces = 8;

} // namespace

FontDatabase::FontDatabase(const FontPreferences& preferences)
    : preferences_(preferences) {
    Result<std::unique_ptr<FontconfigSource>> source =
        FontconfigSource::create();
    if (source.has_value()) {
        fontconfig_ = std::move(*source);
    }
    ft_library_ = create_freetype_library();
}

FontDatabase::~FontDatabase() {
    slots_.clear(); // faces drop their FT references before the library
    destroy_freetype_library(ft_library_);
}

Result<FontId> FontDatabase::primary_face(bool mono, std::uint16_t weight) {
    if (fontconfig_ == nullptr || ft_library_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "FontDatabase: fontconfig or FreeType failed to initialize"));
    }
    // Resolve at the weight class granularity: repeated styles of the
    // same weight reuse the opened face.
    const int query_class = static_cast<int>(mono ? 400 : weight);
    for (std::size_t index = 0; index < slots_.size(); ++index) {
        const FaceEntry& entry = *slots_[index];
        if (entry.mono == mono && entry.weight_class == query_class) {
            return FontId{static_cast<std::uint32_t>(index + 1),
                          entry.generation};
        }
    }
    const std::string_view chain =
        mono ? preferences_.mono_families : preferences_.ui_families;
    Result<FontconfigSource::FacePath> path = fontconfig_->best_match(
        chain, static_cast<std::uint16_t>(query_class));
    if (!path.has_value()) {
        return std::unexpected(path.error());
    }
    // open_face registers the slot; patch the matching class.
    const Result<FontId> id = open_face(*path);
    if (!id.has_value()) {
        return id;
    }
    slots_[id->slot - 1]->weight_class = query_class;
    slots_[id->slot - 1]->mono = mono;
    return id;
}

const std::vector<FontId>& FontDatabase::fallback_faces() {
    if (fallback_resolved_) {
        return fallback_ids_;
    }
    fallback_resolved_ = true;
    if (fontconfig_ == nullptr || ft_library_ == nullptr) {
        return fallback_ids_;
    }
    Result<std::vector<FontconfigSource::FacePath>> paths =
        fontconfig_->sorted_matches(preferences_.ui_families, 400);
    if (!paths.has_value()) {
        return fallback_ids_;
    }
    for (const FontconfigSource::FacePath& path : *paths) {
        if (fallback_ids_.size() >= kMaxFallbackFaces) {
            break;
        }
        // Only open faces not already registered under another identity.
        if (file_slots_.count(path.file) != 0) {
            continue;
        }
        const Result<FontId> id = open_face(path);
        if (id.has_value()) {
            fallback_ids_.push_back(*id);
        }
    }
    return fallback_ids_;
}

FontFace* FontDatabase::find(FontId id) {
    if (id.slot == 0 || id.slot > slots_.size()) {
        return nullptr;
    }
    FaceEntry& entry = *slots_[id.slot - 1];
    if (entry.generation != id.generation) {
        return nullptr;
    }
    return entry.face.get();
}

std::string FontDatabase::primary_face_identity(bool mono) {
    const Result<FontId> id = primary_face(mono, 400);
    if (!id.has_value()) {
        return "(no face)";
    }
    const FontFace* face = find(*id);
    if (face == nullptr) {
        return "(face gone)";
    }
    const FaceEntry& entry = *slots_[id->slot - 1];
    return entry.file + ", " + face->family() + " " + face->style();
}

Result<FontId> FontDatabase::open_face(
    const FontconfigSource::FacePath& path) {
    const auto existing = file_slots_.find(path.file);
    if (existing != file_slots_.end()) {
        const std::uint32_t slot = existing->second;
        return FontId{slot, slots_[slot - 1]->generation};
    }
    std::unique_ptr<FontFace> face =
        FontFace::open(ft_library_, path.file, path.index);
    if (face == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "FontDatabase: FreeType failed to open " + path.file));
    }
    auto entry = std::make_unique<FaceEntry>();
    entry->face = std::move(face);
    entry->file = path.file;
    const std::uint32_t slot = static_cast<std::uint32_t>(slots_.size()) + 1;
    slots_.push_back(std::move(entry));
    file_slots_[path.file] = slot;
    return FontId{slot, 1};
}

} // namespace fluido::text
