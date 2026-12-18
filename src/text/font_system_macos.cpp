// Font discovery on macOS: the font directories fontdb scans, walked and
// parsed from the font files themselves. CoreText is not involved, matching
// the reference's font database.

#include "font_system.hpp"

#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace fluido::text {

void discover_system_fonts(std::vector<FaceInfo>& faces, std::uint32_t& next_id) {
    std::set<std::string> seen;
    scan_font_directory("/Library/Fonts", faces, next_id, seen);
    scan_font_directory("/System/Library/Fonts", faces, next_id, seen);
    // Downloadable fonts; the location varies between macOS releases.
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/System/Library/AssetsV2", ec)) {
        const std::string name = entry.path().filename().string();
        if (name.rfind("com_apple_MobileAsset_Font", 0) == 0) {
            scan_font_directory(entry.path().string(), faces, next_id, seen);
        }
    }
    scan_font_directory("/Network/Library/Fonts", faces, next_id, seen);
    if (const char* home = std::getenv("HOME")) {
        scan_font_directory(std::string(home) + "/Library/Fonts", faces, next_id, seen);
    }
}

}  // namespace fluido::text
