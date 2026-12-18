// Font file scanning shared by every platform, the way fontdb, the
// reference's font database, works: directories are walked recursively for
// ttf, ttc, otf and otc files, and every face is parsed from the font's own
// tables - the family names from the name table (typographic family first,
// then the legacy family), the weight from OS/2 and the monospace flag from
// the post table.

#include "font_system.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SFNT_NAMES_H
#include FT_TRUETYPE_TABLES_H
#include FT_TRUETYPE_TAGS_H

#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace fluido::text {

namespace {

/// The Mac Roman to Unicode mapping, for names of fonts that predate
/// Unicode name records.
const char16_t MAC_ROMAN[128] = {
    u'\u00C4', u'\u00C5', u'\u00C7', u'\u00C9', u'\u00D1', u'\u00D6', u'\u00DC', u'\u00E1',
    u'\u00E0', u'\u00E2', u'\u00E4', u'\u00E3', u'\u00E5', u'\u00E7', u'\u00E9', u'\u00E8',
    u'\u00EA', u'\u00EB', u'\u00ED', u'\u00EC', u'\u00EE', u'\u00EF', u'\u00F1', u'\u00F3',
    u'\u00F2', u'\u00F4', u'\u00F6', u'\u00F5', u'\u00FA', u'\u00F9', u'\u00FB', u'\u00FC',
    u'\u2020', u'\u00B0', u'\u00A2', u'\u00A3', u'\u00A7', u'\u2022', u'\u00B6', u'\u00DF',
    u'\u00AE', u'\u00A9', u'\u2122', u'\u00B4', u'\u00A8', u'\u2260', u'\u00C6', u'\u00D8',
    u'\u221E', u'\u00B1', u'\u2264', u'\u2265', u'\u00A5', u'\u00B5', u'\u2202', u'\u2211',
    u'\u220F', u'\u03C0', u'\u222B', u'\u00AA', u'\u00BA', u'\u03A9', u'\u00E6', u'\u00F8',
    u'\u00BF', u'\u00A1', u'\u00AC', u'\u221A', u'\u0192', u'\u2248', u'\u2206', u'\u00AB',
    u'\u00BB', u'\u2026', u'\u00A0', u'\u00C0', u'\u00C3', u'\u00D5', u'\u0152', u'\u0153',
    u'\u2013', u'\u2014', u'\u201C', u'\u201D', u'\u2018', u'\u2019', u'\u00F7', u'\u25CA',
    u'\u00FF', u'\u0178', u'\u2044', u'\u20AC', u'\u2039', u'\u203A', u'\uFB01', u'\uFB02',
    u'\u2021', u'\u00B7', u'\u201A', u'\u201E', u'\u2030', u'\u00C2', u'\u00CA', u'\u00C1',
    u'\u00CB', u'\u00E8', u'\u00CD', u'\u00CE', u'\u00CF', u'\u00CC', u'\u00D3', u'\u00D4',
    u'\uF8FF', u'\u00D2', u'\u00DA', u'\u00DB', u'\u00D9', u'\u0131', u'\u02C6', u'\u02DC',
    u'\u00AF', u'\u02D8', u'\u02D9', u'\u02DA', u'\u00B8', u'\u02DD', u'\u02DB', u'\u02C7',
};

void encode_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

/// A name string of a Unicode name record: big endian UTF-16.
std::string utf16be_to_utf8(const FT_Byte* data, FT_UInt len) {
    std::string out;
    out.reserve(len / 2);
    for (FT_UInt i = 0; i + 1 < len; i += 2) {
        std::uint32_t cp =
            (static_cast<std::uint32_t>(data[i]) << 8) | static_cast<std::uint32_t>(data[i + 1]);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 3 < len) {
            const std::uint32_t low = (static_cast<std::uint32_t>(data[i + 2]) << 8)
                | static_cast<std::uint32_t>(data[i + 3]);
            if (low >= 0xDC00 && low <= 0xDFFF) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                i += 2;
            }
        }
        encode_utf8(out, cp);
    }
    return out;
}

/// A name string of a Mac Roman name record.
std::string mac_roman_to_utf8(const FT_Byte* data, FT_UInt len) {
    std::string out;
    out.reserve(len);
    for (FT_UInt i = 0; i < len; ++i) {
        const std::uint8_t b = data[i];
        encode_utf8(out, b < 0x80 ? b : MAC_ROMAN[b - 0x80]);
    }
    return out;
}

/// The name records ttf-parser treats as Unicode: any platform 0 record, or
/// a Windows record with the Unicode BMP encoding.
bool unicode_name(const FT_SfntName& name) {
    return name.platform_id == 0 || (name.platform_id == 3 && name.encoding_id == 1);
}

bool mac_roman_name(const FT_SfntName& name) {
    return name.platform_id == 1 && name.encoding_id == 0;
}

bool english_us(const FT_SfntName& name) {
    return name.platform_id == 0 ? name.language_id == 0 : name.language_id == 0x0409;
}

/// The strings of the name records with `name_id`, like fontdb's
/// `collect_families`: every Unicode name in table order, the English one
/// first, with a Mac Roman English name as the fallback when there is no
/// Unicode English name.
std::vector<std::string> collect_names(FT_Face face, FT_UShort name_id) {
    const FT_UInt count = FT_Get_Sfnt_Name_Count(face);
    std::vector<std::string> names;
    std::size_t english = std::string::npos;
    for (FT_UInt i = 0; i < count; ++i) {
        FT_SfntName record;
        if (FT_Get_Sfnt_Name(face, i, &record) != 0) {
            continue;
        }
        if (record.name_id != name_id || !unicode_name(record)) {
            continue;
        }
        if (english == std::string::npos && english_us(record)) {
            english = names.size();
        }
        names.push_back(utf16be_to_utf8(record.string, record.string_len));
    }
    if (names.empty() || english == std::string::npos) {
        for (FT_UInt i = 0; i < count; ++i) {
            FT_SfntName record;
            if (FT_Get_Sfnt_Name(face, i, &record) != 0) {
                continue;
            }
            if (record.name_id == name_id && mac_roman_name(record)
                && record.language_id == 0) {
                names.push_back(mac_roman_to_utf8(record.string, record.string_len));
                break;
            }
        }
    }
    if (english != std::string::npos && english != 0) {
        std::swap(names[0], names[english]);
    }
    return names;
}

/// The CSS weight of the face. ttf-parser snaps the OS/2 weight class to
/// the nine weights of the CSS scale.
std::uint16_t weight_of(FT_Face face) {
    const auto* os2 = static_cast<const TT_OS2*>(FT_Get_Sfnt_Table(face, FT_SFNT_OS2));
    if (!os2) {
        return 400;
    }
    switch (os2->usWeightClass) {
        case 100:
            return 100;
        case 200:
            return 200;
        case 300:
            return 300;
        case 500:
            return 500;
        case 600:
            return 600;
        case 700:
            return 700;
        case 800:
            return 800;
        case 900:
            return 900;
        default:
            return 400;
    }
}

/// The fixed pitch flag of the post table.
bool monospaced(FT_Face face) {
    FT_ULong length = 0;
    if (FT_Load_Sfnt_Table(face, TTAG_post, 0, nullptr, &length) != 0 || length < 16) {
        return false;
    }
    std::vector<FT_Byte> post(length);
    if (FT_Load_Sfnt_Table(face, TTAG_post, 0, post.data(), &length) != 0) {
        return false;
    }
    return post[12] != 0 || post[13] != 0 || post[14] != 0 || post[15] != 0;
}

/// Parses face `index` of the file at `path` into `info`, like fontdb's
/// `parse_face_info`. Returns false when the face has no family name.
bool parse_face(FT_Library lib, const std::string& path, FT_Long index, FaceInfo& info) {
    FT_Face face = nullptr;
    if (FT_New_Face(lib, path.c_str(), index, &face) != 0) {
        return false;
    }
    info.families = collect_names(face, 16);
    if (info.families.empty()) {
        info.families = collect_names(face, 1);
    }
    info.weight = weight_of(face);
    info.monospaced = monospaced(face);
    FT_Done_Face(face);
    return !info.families.empty();
}

bool is_font_file(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    for (char& c : ext) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return ext == ".ttf" || ext == ".ttc" || ext == ".otf" || ext == ".otc";
}

void scan_directory(
    FT_Library lib, const std::string& dir, std::vector<FaceInfo>& faces,
    std::uint32_t& next_id, std::set<std::string>& seen) {
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        const std::filesystem::path path = entry.path();
        // Resolve symlinks once, like fontdb's canonicalize.
        std::error_code canonical_ec;
        const std::filesystem::path real = std::filesystem::weakly_canonical(path, canonical_ec);
        if (canonical_ec || !seen.insert(real.string()).second) {
            continue;
        }
        if (entry.is_directory(ec)) {
            scan_directory(lib, path.string(), faces, next_id, seen);
        } else if (entry.is_regular_file(ec) && is_font_file(path)) {
            FT_Face count_face = nullptr;
            if (FT_New_Face(lib, path.string().c_str(), -1, &count_face) != 0) {
                continue;
            }
            const FT_Long face_count = count_face->num_faces > 0 ? count_face->num_faces : 1;
            FT_Done_Face(count_face);
            for (FT_Long index = 0; index < face_count; ++index) {
                FaceInfo info;
                info.path = path.string();
                info.index = static_cast<std::uint32_t>(index);
                if (parse_face(lib, path.string(), index, info)) {
                    info.id = next_id++;
                    faces.push_back(std::move(info));
                }
            }
        }
    }
}

}  // namespace

void scan_font_directory(
    const std::string& dir, std::vector<FaceInfo>& faces, std::uint32_t& next_id,
    std::set<std::string>& seen) {
    FT_Library lib = nullptr;
    if (FT_Init_FreeType(&lib) != 0) {
        return;
    }
    scan_directory(lib, dir, faces, next_id, seen);
    FT_Done_FreeType(lib);
}

}  // namespace fluido::text
