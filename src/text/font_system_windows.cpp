// Font discovery on Windows: the font directories fontdb scans, walked and
// parsed from the font files themselves. DirectWrite is not involved,
// matching the reference's font database.

#include "font_system.hpp"

#include <cstdlib>
#include <set>
#include <string>
#include <vector>

namespace fluido::text {

void discover_system_fonts(std::vector<FaceInfo>& faces, std::uint32_t& next_id) {
    std::set<std::string> seen;
    std::string root = "C:\\Windows\\Fonts";
    if (const char* system_root = std::getenv("SYSTEMROOT")) {
        root = std::string(system_root) + "\\Fonts";
    }
    scan_font_directory(root, faces, next_id, seen);
    if (const char* profile = std::getenv("USERPROFILE")) {
        const std::string home(profile);
        scan_font_directory(home + "\\AppData\\Local\\Microsoft\\Windows\\Fonts", faces, next_id, seen);
        scan_font_directory(home + "\\AppData\\Roaming\\Microsoft\\Windows\\Fonts", faces, next_id, seen);
    }
}

}  // namespace fluido::text
