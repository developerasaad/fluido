// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Minimal PNG encoder of the capture pipeline: RGBA8 scanlines with
// filter 0, deflated by zlib. Only the test-side capture harness links
// zlib; the libfluido library itself never depends on it.

#include <cstdint>
#include <string>
#include <vector>

#include <fluido/foundation/error.hpp>

namespace fluido::capture {

// Encodes width*height RGBA bytes (row-major, 4 bytes per pixel) as a PNG
// file at `path`. Returns an error when the file cannot be written or the
// inputs are invalid.
Result<void> write_png_rgba(const std::string& path, std::uint32_t width,
                            std::uint32_t height,
                            const std::vector<std::byte>& rgba);

} // namespace fluido::capture
