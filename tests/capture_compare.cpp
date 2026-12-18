// Differential pixel comparison of two capture directories. Decodes every
// PNG of the baseline and the candidate, compares the RGBA bytes exactly,
// writes a difference image per capture and a report, and exits non-zero
// when pixels differ. Port-specific verification for the rust-glass parity
// contract; uses the pinned stb headers like the showcase does.

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace {

struct Picture {
    std::string name;
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

bool load(const std::filesystem::path& path, Picture& picture) {
    int channels = 0;
    stbi_uc* data = stbi_load(path.string().c_str(), &picture.width, &picture.height, &channels, 4);
    if (!data) {
        return false;
    }
    const std::size_t size =
        static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height) * 4;
    picture.rgba.assign(data, data + size);
    stbi_image_free(data);
    return true;
}

/// One capture pair, compared.
struct Diff {
    std::string name;
    bool same_size = true;
    /// Pixels where any channel differs.
    std::uint64_t mismatched = 0;
    /// Largest difference per channel, 0 to 255.
    int max[4] = {0, 0, 0, 0};
    /// Corners of every differing pixel, once one is found.
    int min_x = 0;
    int min_y = 0;
    int max_x = -1;
    int max_y = -1;
    /// Mismatching pixels per 4 by 4 block of the image, row major.
    std::array<std::uint64_t, 16> blocks{};
};

void compare(const Picture& base, const Picture& head, Diff& diff) {
    if (base.width != head.width || base.height != head.height) {
        diff.same_size = false;
        return;
    }
    diff.min_x = head.width;
    diff.min_y = head.height;
    const int block_w = std::max(1, head.width / 4);
    const int block_h = std::max(1, head.height / 4);
    for (int y = 0; y < head.height; ++y) {
        for (int x = 0; x < head.width; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * head.width + x) * 4;
            bool differs = false;
            for (int c = 0; c < 4; ++c) {
                const int d = std::abs(static_cast<int>(base.rgba[i + c])
                                       - static_cast<int>(head.rgba[i + c]));
                diff.max[c] = std::max(diff.max[c], d);
                differs = differs || d != 0;
            }
            if (differs) {
                ++diff.mismatched;
                diff.min_x = std::min(diff.min_x, x);
                diff.max_x = std::max(diff.max_x, x);
                diff.min_y = std::min(diff.min_y, y);
                diff.max_y = std::max(diff.max_y, y);
                const std::size_t bx = std::min<std::size_t>(3, x / block_w);
                const std::size_t by = std::min<std::size_t>(3, y / block_h);
                ++diff.blocks[by * 4 + bx];
            }
        }
    }
    if (diff.mismatched == 0) {
        diff.min_x = 0;
        diff.min_y = 0;
    }
}

/// The difference image: the candidate dimmed to a quarter, differing
/// pixels in red.
bool write_diff(const std::string& path, const Picture& base, const Picture& head) {
    if (base.width != head.width || base.height != head.height) {
        return true;
    }
    std::vector<std::uint8_t> out = head.rgba;
    for (int y = 0; y < head.height; ++y) {
        for (int x = 0; x < head.width; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * head.width + x) * 4;
            bool differs = false;
            for (int c = 0; c < 4; ++c) {
                differs = differs || base.rgba[i + c] != head.rgba[i + c];
                out[i + c] = static_cast<std::uint8_t>(head.rgba[i + c] / 4);
            }
            if (differs) {
                out[i] = 255;
                out[i + 1] = 0;
                out[i + 2] = 0;
                out[i + 3] = 255;
            }
        }
    }
    return stbi_write_png(
               path.c_str(), head.width, head.height, 4, out.data(), head.width * 4)
        != 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: capture_compare BASE_DIR HEAD_DIR OUT_DIR\n");
        return 2;
    }
    const std::filesystem::path base_dir(argv[1]);
    const std::filesystem::path head_dir(argv[2]);
    const std::filesystem::path out_dir(argv[3]);

    std::vector<std::filesystem::path> names;
    for (const auto& entry : std::filesystem::directory_iterator(base_dir)) {
        if (entry.path().extension() == ".png") {
            names.push_back(entry.path().filename());
        }
    }
    std::sort(names.begin(), names.end());
    if (names.empty()) {
        std::fprintf(stderr, "capture_compare: no PNGs in %s\n", base_dir.string().c_str());
        return 2;
    }
    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);
    if (ec) {
        std::fprintf(stderr, "capture_compare: cannot create %s\n", out_dir.string().c_str());
        return 2;
    }

    std::string report;
    bool mismatched_any = false;
    bool structural = false;
    for (const std::filesystem::path& name : names) {
        Picture base;
        Picture head;
        if (!load(base_dir / name, base)) {
            std::fprintf(stderr, "capture_compare: cannot read %s\n", (base_dir / name).string().c_str());
            structural = true;
            continue;
        }
        if (!load(head_dir / name, head)) {
            report += name.string() + ": MISSING in " + head_dir.string() + "\n";
            structural = true;
            continue;
        }
        Diff diff;
        diff.name = name.string();
        compare(base, head, diff);
        char line[512];
        if (!diff.same_size) {
            std::snprintf(
                line, sizeof line, "%s: SIZE %dx%d vs %dx%d\n", diff.name.c_str(), base.width,
                base.height, head.width, head.height);
            report += line;
            structural = true;
            continue;
        }
        const std::uint64_t total =
            static_cast<std::uint64_t>(head.width) * static_cast<std::uint64_t>(head.height);
        const double share =
            total == 0 ? 0.0 : 100.0 * static_cast<double>(diff.mismatched) / static_cast<double>(total);
        std::snprintf(
            line, sizeof line,
            "%s: %llu / %llu pixels (%.4f%%), max r %d g %d b %d a %d, box x %d..%d y %d..%d\n",
            diff.name.c_str(), static_cast<unsigned long long>(diff.mismatched),
            static_cast<unsigned long long>(total), share, diff.max[0], diff.max[1], diff.max[2],
            diff.max[3], diff.min_x, diff.max_x, diff.min_y, diff.max_y);
        report += line;
        if (diff.mismatched != 0) {
            mismatched_any = true;
            std::snprintf(
                line, sizeof line, "  blocks: %llu %llu %llu %llu / %llu %llu %llu %llu / %llu %llu %llu %llu / %llu %llu %llu %llu\n",
                static_cast<unsigned long long>(diff.blocks[0]),
                static_cast<unsigned long long>(diff.blocks[1]),
                static_cast<unsigned long long>(diff.blocks[2]),
                static_cast<unsigned long long>(diff.blocks[3]),
                static_cast<unsigned long long>(diff.blocks[4]),
                static_cast<unsigned long long>(diff.blocks[5]),
                static_cast<unsigned long long>(diff.blocks[6]),
                static_cast<unsigned long long>(diff.blocks[7]),
                static_cast<unsigned long long>(diff.blocks[8]),
                static_cast<unsigned long long>(diff.blocks[9]),
                static_cast<unsigned long long>(diff.blocks[10]),
                static_cast<unsigned long long>(diff.blocks[11]),
                static_cast<unsigned long long>(diff.blocks[12]),
                static_cast<unsigned long long>(diff.blocks[13]),
                static_cast<unsigned long long>(diff.blocks[14]),
                static_cast<unsigned long long>(diff.blocks[15]));
            report += line;
            if (!write_diff((out_dir / name).string(), base, head)) {
                std::fprintf(stderr, "capture_compare: cannot write %s\n", (out_dir / name).string().c_str());
            }
        }
    }
    std::FILE* const file = std::fopen((out_dir / "report.txt").string().c_str(), "wb");
    if (file) {
        std::fputs(report.c_str(), file);
        std::fclose(file);
    }
    std::fputs(report.c_str(), stdout);
    if (structural) {
        return 2;
    }
    return mismatched_any ? 1 : 0;
}
