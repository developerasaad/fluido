// Generated wallpapers and cover art, so the showcase ships without images.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace fluido::showcase {

enum class Kind {
    Dunes,
    Aurora,
    Petals,
    Ribbons,
    Grid,
    Plain,
};

struct Wallpaper {
    const char* name;
    bool dark;
    Kind kind;

    /// RGBA pixels, 3:2. Uses all cores.
    std::vector<std::uint8_t> render(std::uint32_t w, std::uint32_t h) const;
};

/// The wallpapers, in sidebar order.
extern const Wallpaper WALLPAPERS[];
std::size_t wallpaper_count();

/// Square cover art number `i`.
std::vector<std::uint8_t> cover(std::size_t i, std::uint32_t n);

}  // namespace fluido::showcase
