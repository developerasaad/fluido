// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The capture harness of the Phase 5 snapshot pipeline
// (IMPLEMENTATION.txt 11 + the owner's snapshot mandate): runs the
// demonstration scenes, validates every capture against its bands and the
// blank-frame rule, writes PNG files and prints one manifest line per
// capture. scripts/capture.sh orchestrates this executable; GitHub
// Actions consumes the script.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "fontconfig_source.hpp"
#include "png_writer.hpp"
#include "scenes.hpp"

using namespace fluido;
using fluido::capture::SceneCapture;

namespace {

// The mean BT.601 luma of a pixel region (encoded-byte scale).
bool region_luma(const CapturedImage& image, const capture::Band& band,
                 double& mean_out) {
    const std::int32_t width =
        static_cast<std::int32_t>(image.size.width);
    const std::int32_t height =
        static_cast<std::int32_t>(image.size.height);
    const std::int32_t x0 = std::max<std::int32_t>(0, band.x);
    const std::int32_t y0 = std::max<std::int32_t>(0, band.y);
    const std::int32_t x1 = std::min(width, band.x + band.width);
    const std::int32_t y1 = std::min(height, band.y + band.height);
    if (x1 <= x0 || y1 <= y0) {
        return false; // the band is outside the capture: invalid scene
    }
    double sum = 0.0;
    std::size_t count = 0;
    for (std::int32_t y = y0; y < y1; ++y) {
        for (std::int32_t x = x0; x < x1; ++x) {
            const std::size_t at =
                (std::size_t(y) * width + x) * 4;
            const double luma =
                0.299 * double(image.data[at]) +
                0.587 * double(image.data[at + 1]) +
                0.114 * double(image.data[at + 2]);
            sum += luma;
            ++count;
        }
    }
    mean_out = sum / double(count);
    return true;
}

// The fraction of pixels meaningfully different from the scene's own
// corner background sample (blank-frame detection).
double content_fraction(const CapturedImage& image) {
    const std::size_t pixels =
        std::size_t(image.size.width) * image.size.height;
    if (pixels == 0) {
        return 0.0;
    }
    const std::size_t corner = 0; // top-left pixel is the background sample
    const std::uint8_t bg[4] = {
        std::uint8_t(image.data[corner * 4 + 0]),
        std::uint8_t(image.data[corner * 4 + 1]),
        std::uint8_t(image.data[corner * 4 + 2]),
        std::uint8_t(image.data[corner * 4 + 3]),
    };
    std::size_t different = 0;
    for (std::size_t i = 0; i < pixels; ++i) {
        const std::size_t at = i * 4;
        if (std::abs(int(image.data[at]) - int(bg[0])) > 8 ||
            std::abs(int(image.data[at + 1]) - int(bg[1])) > 8 ||
            std::abs(int(image.data[at + 2]) - int(bg[2])) > 8) {
            ++different;
        }
    }
    return double(different) / double(pixels);
}

// The fraction of pixels of a region within tolerance of a color: the
// hit count of an ink check.
std::size_t region_ink_hits(const CapturedImage& image,
                            const capture::InkCheck& check) {
    const std::int32_t width =
        static_cast<std::int32_t>(image.size.width);
    const std::int32_t height =
        static_cast<std::int32_t>(image.size.height);
    const std::int32_t x0 = std::max<std::int32_t>(0, check.x);
    const std::int32_t y0 = std::max<std::int32_t>(0, check.y);
    const std::int32_t x1 = std::min(width, check.x + check.width);
    const std::int32_t y1 = std::min(height, check.y + check.height);
    if (x1 <= x0 || y1 <= y0) {
        return 0; // the region is outside the capture
    }
    const Srgb8 want = check.color.to_srgb8();
    std::size_t hits = 0;
    for (std::int32_t y = y0; y < y1; ++y) {
        for (std::int32_t x = x0; x < x1; ++x) {
            const std::size_t at = (std::size_t(y) * width + x) * 4;
            if (std::abs(int(image.data[at]) - int(want.r)) <=
                    check.tolerance &&
                std::abs(int(image.data[at + 1]) - int(want.g)) <=
                    check.tolerance &&
                std::abs(int(image.data[at + 2]) - int(want.b)) <=
                    check.tolerance) {
                ++hits;
            }
        }
    }
    return hits;
}

int validate_capture(const SceneCapture& capture) {
    int failures = 0;
    // Blank-frame rule: content must exist.
    const double fraction = content_fraction(capture.image);
    if (fraction < capture.min_content_fraction) {
        std::printf(
            "  INVALID %s: content fraction %.4f below %.4f\n",
            capture.stem.c_str(), fraction, capture.min_content_fraction);
        ++failures;
    }
    // Band rules: luminance inside the expected range.
    for (const capture::Band& band : capture.bands) {
        double mean = 0.0;
        if (!region_luma(capture.image, band, mean)) {
            std::printf("  INVALID %s: band outside the capture\n",
                        capture.stem.c_str());
            ++failures;
            continue;
        }
        if (mean < band.min_luma || mean > band.max_luma) {
            std::printf(
                "  INVALID %s: band luma %.1f outside [%.1f, %.1f]\n",
                capture.stem.c_str(), mean, band.min_luma, band.max_luma);
            ++failures;
        }
    }
    // Ink rules: the targeted colors must actually appear (missing
    // selection/caret/underline/material draws are failures).
    for (const capture::InkCheck& check : capture.ink_checks) {
        const std::size_t hits = region_ink_hits(capture.image, check);
        if (hits < check.min_hits) {
            std::printf(
                "  INVALID %s: ink check '%s' found %zu hit(s), needs %zu "
                "(color %u,%u,%u tol %d in %dx%d at %d,%d)\n",
                capture.stem.c_str(), check.label, hits, check.min_hits,
                unsigned(check.color.to_srgb8().r),
                unsigned(check.color.to_srgb8().g),
                unsigned(check.color.to_srgb8().b), check.tolerance,
                check.width, check.height, check.x, check.y);
            ++failures;
        }
    }
    // Alpha: opaque captures must be fully opaque.
    bool opaque = true;
    std::size_t checked = 0;
    for (std::size_t i = 3; i < capture.image.data.size(); i += 4) {
        if (std::to_integer<int>(capture.image.data[i]) != 255) {
            opaque = false;
            break;
        }
        ++checked;
    }
    if (checked == 0) {
        opaque = false; // an empty image is not a capture
    }
    if (!opaque && capture.image.alpha == TargetAlpha::Opaque) {
        std::printf("  INVALID %s: alpha is not opaque\n",
                    capture.stem.c_str());
        ++failures;
    }
    // Premultiplied-transparent captures must hold genuinely
    // translucent pixels, not a uniform fully-opaque output.
    if (capture.image.alpha != TargetAlpha::Opaque &&
        capture.min_transparent_fraction > 0.0) {
        const std::size_t pixels =
            std::size_t(capture.image.size.width) *
            capture.image.size.height;
        std::size_t translucent = 0;
        for (std::size_t i = 3; i < capture.image.data.size(); i += 4) {
            if (std::to_integer<int>(capture.image.data[i]) < 250) {
                ++translucent;
            }
        }
        const double fraction =
            pixels == 0
                ? 0.0
                : double(translucent) / double(pixels);
        if (fraction < capture.min_transparent_fraction) {
            std::printf(
                "  INVALID %s: translucent fraction %.4f below %.4f\n",
                capture.stem.c_str(), fraction,
                capture.min_transparent_fraction);
            ++failures;
        }
    }
    return failures;
}

} // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::string output_dir = ".";
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            output_dir = argv[++i];
        } else {
            std::fprintf(stderr,
                          "usage: fluido_capture --output DIRECTORY\n");
            return 2;
        }
    }

    const Result<std::vector<SceneCapture>> scenes = capture::run_all_scenes();
    if (!scenes.has_value()) {
        std::printf("fluido_capture: scene rendering failed: %s\n",
                    scenes.error().message().c_str());
        return 1;
    }

    int failures = 0;
    for (const SceneCapture& capture : *scenes) {
        const std::string path =
            output_dir + "/" + capture.stem + ".png";
        const Result<void> written = capture::write_png_rgba(
            path, capture.image.size.width, capture.image.size.height,
            capture.image.data);
        if (!written.has_value()) {
            std::printf("fluido_capture: writing %s failed: %s\n",
                        path.c_str(), written.error().message().c_str());
            ++failures;
            continue;
        }
        failures += validate_capture(capture);
        // One manifest line per capture: file, scenario, resolution,
        // scale, appearance (the commit and backend live in capture.sh's
        // manifest header).
        std::printf(
            "CAPTURE|%s|W=%u,H=%u|scale=%.2f|appearance=%s|%s\n",
            (capture.stem + ".png").c_str(), capture.image.size.width,
            capture.image.size.height, capture.scale,
            capture.appearance.c_str(), capture.scenario.c_str());
    }
    std::printf("fluido_capture: %zu capture(s), %d invalid\n",
                scenes->size(), failures);
    // The scenes minted Fontconfig state through their text systems; the
    // exit seam releases it (the pattern of every text-using executable).
    fluido::text::finalize_process_fonts();
    return failures == 0 ? 0 : 1;
}
