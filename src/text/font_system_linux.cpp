// Font discovery on Linux: the directories of the fontconfig configuration,
// walked and parsed the way fontdb's fontconfig build does it. Without
// fontconfig, fontdb's plain directory list is used.

#include "font_system.hpp"

#include <fontconfig/fontconfig.h>

#include <cstdlib>
#include <set>
#include <string>
#include <vector>

namespace fluido::text {

namespace {

std::vector<std::string> home_paths() {
    std::vector<std::string> dirs;
    if (const char* home = std::getenv("HOME")) {
        dirs.push_back(std::string(home) + "/.fonts");
        dirs.push_back(std::string(home) + "/.local/share/fonts");
    }
    return dirs;
}

std::vector<std::string> fontconfig_dirs() {
    std::vector<std::string> dirs;
    if (!FcInit()) {
        return dirs;
    }
    FcConfig* config = FcConfigGetCurrent();
    FcStrList* list = FcConfigGetFontDirs(config);
    if (list) {
        for (const FcChar8* dir = FcStrListNext(list); dir; dir = FcStrListNext(list)) {
            dirs.push_back(reinterpret_cast<const char*>(dir));
        }
        FcStrListDone(list);
    }
    FcFini();
    return dirs;
}

}  // namespace

void discover_system_fonts(std::vector<FaceInfo>& faces, std::uint32_t& next_id) {
    std::vector<std::string> dirs = fontconfig_dirs();
    if (dirs.empty()) {
        // fontdb without the fontconfig feature scans these.
        dirs.push_back("/usr/share/fonts");
        dirs.push_back("/usr/local/share/fonts");
        for (std::string& home : home_paths()) {
            dirs.push_back(std::move(home));
        }
    }
    std::set<std::string> seen;
    for (const std::string& dir : dirs) {
        scan_font_directory(dir, faces, next_id, seen);
    }
}

}  // namespace fluido::text
