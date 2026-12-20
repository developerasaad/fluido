// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private text domain header: the Fontconfig query seam declaration.
// fontconfig_source.cpp holds the C API usage; callers pass comma-separated
// family chains and semantic (CSS-like) weights.

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <fluido/foundation/error.hpp>

// Export control for libfluido (see foundation/geometry.hpp): the test
// executables link the shared library through this designated seam like
// the graphics CPU seams.
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido::text {

// Releases the process-wide Fontconfig state after the last text system
// of the embedding process is gone. Fontconfig's global config survives
// per process by design (FcInit mints it; FcFini releases it), so the
// library never tears it down on its own - the embedding application
// (or a test acting as one) finalizes it at shutdown to close its
// resource lifetime explicitly.
FLUIDO_API void finalize_process_fonts();

class FontconfigSource {
public:
    struct FacePath {
        std::string file;
        int index = 0;
        std::string family;
        std::string style;
        int weight = 80; // Fontconfig weight scale
    };

    static Result<std::unique_ptr<FontconfigSource>> create();
    ~FontconfigSource();

    FontconfigSource(const FontconfigSource&) = delete;
    FontconfigSource& operator=(const FontconfigSource&) = delete;

    // Single best concrete face for the chain and weight.
    [[nodiscard]] Result<FacePath> best_match(std::string_view families,
                                              std::uint16_t weight);

    // Ranked candidate faces for fallback resolution.
    [[nodiscard]] Result<std::vector<FacePath>> sorted_matches(
        std::string_view families, std::uint16_t weight);

private:
    FontconfigSource();
    static FacePath face_path_of(void* pattern);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido::text
