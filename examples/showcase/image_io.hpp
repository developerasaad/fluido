// Image decoding and encoding for the showcase: dropped pictures come in
// as PNG or JPEG and leave as RGBA, captures are written as PNG. Wraps the
// pinned stb headers (third_party/stb, public domain / MIT).

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fluido::showcase {

/// A decoded RGBA picture.
struct DecodedImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

/// Decodes `path` (PNG or JPEG) into RGBA. Downsizes so neither side is
/// larger than `max_side`, with the box-ish triangle filter of the
/// reference. Nothing when the file is not a picture.
std::optional<DecodedImage> load_image(const std::string& path, std::uint32_t max_side);

/// Writes `rgba` as a PNG. Returns false when the file cannot be written.
bool save_png(const std::string& path, std::uint32_t width, std::uint32_t height,
              const std::uint8_t* rgba);

/// Heap allocations and reallocations since the start of the process, for
/// the frame budget. The reference installs a counting allocator; C++
/// cannot replace the global allocator portably, so the budget reports
/// the allocation count as unavailable and compares the frames it can
/// measure.
bool allocations_available();

}  // namespace fluido::showcase
