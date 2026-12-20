// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "layout_assembly.hpp"

#include <cmath>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>

#include "font_database.hpp"
#include "glyph_rasterizer.hpp"

#include <fluido/text/text_system.hpp>

namespace fluido {

struct TextSystem::Impl {
    explicit Impl(const FontPreferences& preferences)
        : database(preferences) {}

    text::FontDatabase database;
    text::GlyphRasterizer rasterizer;

    // The layout cache: the shaping inputs identify the immutable payload,
    // never an application string_view (the text is copied into the key).
    struct LayoutCacheKey {
        std::string text;
        TextRole role = TextRole::Body;
        float size = 0.0F;
        std::uint16_t weight = 400;
        float line_height = 0.0F;
        float max_width = 0.0F;
        std::uint32_t max_lines = 0;
        TextDirectionFlag direction = TextDirectionFlag::Ltr;

        bool operator==(const LayoutCacheKey& other) const noexcept {
            return text == other.text && role == other.role &&
                   size == other.size && weight == other.weight &&
                   line_height == other.line_height &&
                   max_width == other.max_width &&
                   max_lines == other.max_lines &&
                   direction == other.direction;
        }
        struct Hash {
            std::size_t operator()(const LayoutCacheKey& key) const noexcept {
                std::size_t value = std::hash<std::string>{}(key.text);
                const char* bytes = reinterpret_cast<const char*>(&key.size);
                for (std::size_t i = 0; i < sizeof(float); ++i) {
                    value = value * 31U + static_cast<unsigned char>(bytes[i]);
                }
                value = value * 31U + static_cast<std::size_t>(key.max_lines);
                value = value * 31U + static_cast<std::size_t>(key.role);
                value = value * 31U + static_cast<std::size_t>(key.weight);
                value = value * 31U + static_cast<std::size_t>(key.direction);
                return value;
            }
        };
    };

    static constexpr std::size_t kMaxLayoutEntries = 128;
    struct LayoutEntry {
        std::shared_ptr<const TextLayout::Impl> payload;
        std::uint64_t last_use = 0;
    };
    std::unordered_map<LayoutCacheKey, LayoutEntry, LayoutCacheKey::Hash>
        layouts;
    std::uint64_t layout_clock = 0;
};

TextSystem::TextSystem() = default;

TextSystem::~TextSystem() = default;

Result<std::unique_ptr<TextSystem>> TextSystem::create(
    const FontPreferences& preferences) {
    auto result =
        std::unique_ptr<TextSystem>(new TextSystem());
    result->impl_ = std::make_unique<Impl>(preferences);
    // Fail creation when the font environment cannot resolve any face at
    // all: every later layout would fail anyway.
    const Result<FontId> probe = result->impl_->database.primary_face(false, 400);
    if (!probe.has_value()) {
        return std::unexpected(probe.error());
    }
    return result;
}

Result<TextLayout> TextSystem::layout(std::string_view text,
                                      const TextStyle& style,
                                      const TextConstraints& constraints,
                                      TextDirectionFlag direction) {
    Impl::LayoutCacheKey key;
    key.text.assign(text);
    key.role = style.role();
    key.size = style.metrics().size;
    key.weight = style.metrics().weight;
    key.line_height = style.metrics().line_height;
    key.max_width = constraints.max_width;
    key.max_lines = constraints.max_lines;
    key.direction = direction;
    const auto found = impl_->layouts.find(key);
    if (found != impl_->layouts.end()) {
        found->second.last_use = ++impl_->layout_clock;
        // The cached payload is shared, never moved out: a hit hands the
        // caller a copy of the shared immutable payload so the entry
        // serves the next identical request too.
        return TextLayout(
            std::shared_ptr<const TextLayout::Impl>(found->second.payload));
    }
    Result<TextLayout> assembled = text::LayoutFactory::assemble(
        text, style, constraints, direction, impl_->database);
    if (!assembled.has_value()) {
        return assembled;
    }
    if (impl_->layouts.size() >= Impl::kMaxLayoutEntries) {
        auto oldest = impl_->layouts.begin();
        for (auto it = impl_->layouts.begin(); it != impl_->layouts.end();
             ++it) {
            if (it->second.last_use < oldest->second.last_use) {
                oldest = it;
            }
        }
        impl_->layouts.erase(oldest);
    }
    // The assembled layout's payload is the cached entry; a cache hit of
    // the same inputs later returns the same immutable payload, so scene
    // diffs compare equal.
    auto inserted = impl_->layouts.emplace(key, Impl::LayoutEntry{});
    inserted.first->second.payload = assembled->impl_;
    inserted.first->second.last_use = ++impl_->layout_clock;
    return assembled;
}

Result<FontMetrics> TextSystem::font_metrics(FontId font, float size) {
    if (!(size > 0.0F) || !std::isfinite(size)) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextSystem::font_metrics: size must be positive and finite"));
    }
    text::FontFace* face = impl_->database.find(font);
    if (face == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "TextSystem::font_metrics: font id is stale or foreign"));
    }
    const std::uint32_t pixel_height = std::max<std::uint32_t>(
        1U, static_cast<std::uint32_t>(std::lround(size)));
    if (!face->set_pixel_height(pixel_height)) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "TextSystem::font_metrics: FreeType rejected the size"));
    }
    const text::FaceMetrics raw = face->metrics();
    const double units_per_px = double(size) / double(pixel_height);
    FontMetrics metrics;
    metrics.ascent = static_cast<float>(double(raw.ascender) / 64.0 * units_per_px);
    metrics.descent = static_cast<float>(
        -double(raw.descender) / 64.0 * units_per_px);
    metrics.line_height =
        static_cast<float>(double(raw.height) / 64.0 * units_per_px);
    return metrics;
}

Result<GlyphRaster> TextSystem::rasterize_glyph(const GlyphKey& key) {
    text::FontFace* face = impl_->database.find(key.font);
    if (face == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "TextSystem::rasterize_glyph: font id is stale or foreign"));
    }
    if (key.raster_height_px == 0 || key.raster_height_px > 4096) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextSystem::rasterize_glyph: raster height must be 1..4096 "
            "pixels"));
    }
    const GlyphRaster* cached = impl_->rasterizer.find(
        *face, key.font, key.glyph, key.raster_height_px);
    if (cached == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "TextSystem::rasterize_glyph: FreeType rejected the glyph"));
    }
    return *cached;
}

std::string TextSystem::default_face_identity() const {
    return impl_->database.primary_face_identity(false);
}

} // namespace fluido
