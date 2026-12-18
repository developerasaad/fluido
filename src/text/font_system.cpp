#include "font_system.hpp"

#include <algorithm>
#include <map>
#include <unordered_map>

#include <hb-ft.h>
#include <hb-ot.h>
#include <unicode/uscript.h>

namespace fluido::text {

Face::~Face() {
    if (hb) hb_font_destroy(hb);
    if (hb_face) hb_face_destroy(hb_face);
    if (ft) FT_Done_Face(ft);
}

struct FontDatabase::Cache {
    FT_Library library = nullptr;
    std::vector<FaceInfo> faces;
    std::unordered_map<std::uint32_t, std::unique_ptr<Face>> loaded;
    std::uint32_t next_id = 1;
    /// Memory-loaded fonts (kept alive for FreeType).
    std::vector<std::vector<std::uint8_t>> owned;
    /// Match key cache per (family, weight).
    std::map<std::pair<std::string, std::uint16_t>, std::vector<MatchKey>> matches;
};

FontDatabase::FontDatabase() : cache_(std::make_unique<Cache>()) {
    FT_Init_FreeType(&cache_->library);
}

FontDatabase::~FontDatabase() {
    cache_->loaded.clear();
    if (cache_->library) FT_Done_FreeType(cache_->library);
}

void FontDatabase::load_system_fonts() {
    discover_system_fonts(cache_->faces, cache_->next_id);
    cache_->matches.clear();
}

void FontDatabase::load_font_data(std::vector<std::uint8_t> bytes) {
    FaceInfo info;
    info.id = cache_->next_id++;
    info.index = 0;
    // Read families and weight through FreeType.
    FT_Face ft = nullptr;
    if (FT_New_Memory_Face(
            cache_->library, bytes.data(), static_cast<FT_Long>(bytes.size()), 0, &ft)
        == 0) {
        if (ft->family_name) info.families.emplace_back(ft->family_name);
        if (ft->style_name) info.families.emplace_back(ft->style_name);
        info.weight = (ft->style_flags & FT_STYLE_FLAG_BOLD) ? 700 : 400;
        info.monospaced = FT_IS_FIXED_WIDTH(ft) != 0;
        // The face is reloaded on demand; drop this one.
        FT_Done_Face(ft);
    }
    info.path.clear();
    cache_->owned.push_back(std::move(bytes));
    // The path field carries the index into `owned` for memory faces.
    info.index = static_cast<std::uint32_t>(cache_->owned.size() - 1);
    cache_->faces.push_back(std::move(info));
    cache_->matches.clear();
}

bool FontDatabase::face_has_family(std::uint32_t id, std::string_view family) const {
    const FaceInfo* f = info(id);
    if (!f) return false;
    return std::any_of(
        f->families.begin(), f->families.end(), [&](const std::string& name) { return name == family; });
}

std::uint32_t FontDatabase::query(std::string_view family, std::uint16_t weight) const {
    // fontdb's query: exact family match (case-insensitive), then the
    // closest weight, then the first face.
    std::uint32_t best = 0;
    std::uint32_t best_diff = 0xFFFFFFFFu;
    for (const FaceInfo& f : cache_->faces) {
        const bool match = std::any_of(
            f.families.begin(), f.families.end(), [&](const std::string& name) {
                return name.size() == family.size()
                    && std::equal(
                           name.begin(), name.end(), family.begin(), [](char a, char b) {
                               return std::tolower(static_cast<unsigned char>(a))
                                  == std::tolower(static_cast<unsigned char>(b));
                           });
            });
        if (!match) continue;
        const std::uint32_t diff = f.weight > weight ? f.weight - weight : weight - f.weight;
        if (diff < best_diff) {
            best_diff = diff;
            best = f.id;
        }
    }
    return best;
}

const std::vector<MatchKey>& FontDatabase::match_keys(
    std::string_view family, std::uint16_t weight) const {
    std::string key(family);
    auto [it, inserted] = cache_->matches.try_emplace(std::make_pair(key, weight));
    if (inserted) {
        std::vector<MatchKey> keys;
        keys.reserve(cache_->faces.size());
        for (const FaceInfo& f : cache_->faces) {
            keys.push_back(MatchKey{
                static_cast<std::uint32_t>(f.weight > weight ? f.weight - weight : weight - f.weight),
                false,
                f.id});
        }
        std::sort(
            keys.begin(), keys.end(), [](const MatchKey& a, const MatchKey& b) {
                if (a.weight_diff != b.weight_diff) return a.weight_diff < b.weight_diff;
                return a.id < b.id;
            });
        // The best query match goes to the front, as in get_font_matches.
        const std::uint32_t q = query(family, weight);
        if (q) {
            auto at = std::find_if(keys.begin(), keys.end(), [&](const MatchKey& k) { return k.id == q; });
            if (at != keys.end()) {
                const MatchKey m = *at;
                keys.erase(at);
                keys.insert(keys.begin(), m);
            }
        }
        it->second = std::move(keys);
    }
    return it->second;
}

Face* FontDatabase::face(std::uint32_t id) {
    auto [it, inserted] = cache_->loaded.try_emplace(id);
    if (inserted) {
        const FaceInfo* info_ = info(id);
        if (!info_) {
            it->second.reset();
            cache_->loaded.erase(it);
            return nullptr;
        }
        auto f = std::make_unique<Face>();
        const FaceInfo& fi = *info_;
        if (fi.path.empty()) {
            const auto& bytes = cache_->owned[fi.index];
            FT_New_Memory_Face(
                cache_->library, bytes.data(), static_cast<FT_Long>(bytes.size()), 0, &f->ft);
        } else {
            FT_New_Face(cache_->library, fi.path.c_str(), static_cast<FT_Long>(fi.index), &f->ft);
        }
        if (!f->ft) {
            it->second.reset();
            cache_->loaded.erase(it);
            return nullptr;
        }
        FT_Select_Charmap(f->ft, FT_ENCODING_UNICODE);
        f->weight = fi.weight;
        f->monospaced = fi.monospaced;
        const float upem = static_cast<float>(f->ft->units_per_EM);
        if (upem > 0.0f) {
            f->ascent = static_cast<float>(f->ft->ascender) / upem;
            // cosmic-text: descent = -metrics.descent / scale (positive).
            f->descent = -static_cast<float>(f->ft->descender) / upem;
        }
        // HarfBuzz font over the same font data, shaping at em scale with
        // the pure OpenType backend: positions come back in font units,
        // the same numbers harfrust produces for cosmic-text.
        f->hb_face = hb_ft_face_create_referenced(f->ft);
        f->hb = hb_font_create(f->hb_face);
        hb_ot_font_set_funcs(f->hb);
        hb_font_set_scale(f->hb, f->ft->units_per_EM, f->ft->units_per_EM);
        it->second = std::move(f);
    }
    return it->second.get();
}

const FaceInfo* FontDatabase::info(std::uint32_t id) const {
    for (const FaceInfo& f : cache_->faces) {
        if (f.id == id) return &f;
    }
    return nullptr;
}

bool FontDatabase::face_has_codepoint(std::uint32_t id, std::uint32_t cp) {
    Face* f = face(id);
    return f && f->ft && FT_Get_Char_Index(f->ft, cp) != 0;
}

std::string_view FontDatabase::face_name(std::uint32_t id) const {
    const FaceInfo* f = info(id);
    if (f && !f->families.empty()) return f->families.front();
    static constexpr std::string_view invalid = "invalid font id";
    return invalid;
}

// --- Fallback lists (cosmic-text PlatformFallback) --------------------------

const std::vector<std::string_view>& FontDatabase::common_fallback() {
#if defined(_WIN32)
    static const std::vector<std::string_view> list = {
        "Segoe UI", "Segoe UI Emoji", "Segoe UI Symbol", "Segoe UI Historic"};
#elif defined(__APPLE__)
    static const std::vector<std::string_view> list = {
        "Helvetica Neue",
        "Arial",
        "Apple Color Emoji",
    };
#else
    static const std::vector<std::string_view> list = {
        "Noto Sans",
        "DejaVu Sans",
        "FreeSans",
        "Noto Sans Mono",
        "DejaVu Sans Mono",
        "FreeMono",
        "Noto Sans Symbols",
        "Noto Sans Symbols2",
        "Noto Color Emoji",
    };
#endif
    return list;
}

// Script tags for the fallback table (OpenType-style fourcc).
constexpr std::uint32_t tag(const char (&s)[5]) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(s[0])) << 24
         | static_cast<std::uint32_t>(static_cast<unsigned char>(s[1])) << 16
         | static_cast<std::uint32_t>(static_cast<unsigned char>(s[2])) << 8
         | static_cast<std::uint32_t>(static_cast<unsigned char>(s[3]));
}


const std::vector<std::string_view>& FontDatabase::script_fallback(std::uint32_t script) {
    static const std::vector<std::string_view> none;
    static const std::vector<std::string_view> adlam = {"Noto Sans Adlam", "Noto Sans Adlam Unjoined"};
    static const std::vector<std::string_view> arabic = {"Noto Sans Arabic"};
    static const std::vector<std::string_view> armenian = {"Noto Sans Armenian"};
    static const std::vector<std::string_view> bengali = {"Noto Sans Bengali"};
    static const std::vector<std::string_view> braille = {"FreeMono"};
    static const std::vector<std::string_view> buhid = {"Noto Sans Buhid"};
    static const std::vector<std::string_view> chakma = {"Noto Sans Chakma"};
    static const std::vector<std::string_view> cherokee = {"Noto Sans Cherokee"};
    static const std::vector<std::string_view> deseret = {"Noto Sans Deseret"};
    static const std::vector<std::string_view> devanagari = {"Noto Sans Devanagari"};
    static const std::vector<std::string_view> ethiopic = {"Noto Sans Ethiopic"};
    static const std::vector<std::string_view> georgian = {"Noto Sans Georgian"};
    static const std::vector<std::string_view> gothic = {"Noto Sans Gothic"};
    static const std::vector<std::string_view> grantha = {"Noto Sans Grantha"};
    static const std::vector<std::string_view> gujarati = {"Noto Sans Gujarati"};
    static const std::vector<std::string_view> gurmukhi = {"Noto Sans Gurmukhi"};
    static const std::vector<std::string_view> han = {"Noto Sans CJK SC"};
    static const std::vector<std::string_view> hangul = {"Noto Sans CJK KR"};
    static const std::vector<std::string_view> han_ja = {"Noto Sans CJK JP"};
    static const std::vector<std::string_view> hanunoo = {"Noto Sans Hanunoo"};
    static const std::vector<std::string_view> hebrew = {"Noto Sans Hebrew"};
    static const std::vector<std::string_view> javanese = {"Noto Sans Javanese"};
    static const std::vector<std::string_view> kannada = {"Noto Sans Kannada"};
    static const std::vector<std::string_view> khmer = {"Noto Sans Khmer"};
    static const std::vector<std::string_view> lao = {"Noto Sans Lao"};
    static const std::vector<std::string_view> malayalam = {"Noto Sans Malayalam"};
    static const std::vector<std::string_view> mongolian = {"Noto Sans Mongolian"};
    static const std::vector<std::string_view> myanmar = {"Noto Sans Myanmar"};
    static const std::vector<std::string_view> oriya = {"Noto Sans Oriya"};
    static const std::vector<std::string_view> runic = {"Noto Sans Runic"};
    static const std::vector<std::string_view> sinhala = {"Noto Sans Sinhala"};
    static const std::vector<std::string_view> syriac = {"Noto Sans Syriac"};
    static const std::vector<std::string_view> tagalog = {"Noto Sans Tagalog"};
    static const std::vector<std::string_view> tagbanwa = {"Noto Sans Tagbanwa"};
    static const std::vector<std::string_view> tai_le = {"Noto Sans Tai Le"};
    static const std::vector<std::string_view> tai_tham = {"Noto Sans Tai Tham"};
    static const std::vector<std::string_view> tai_viet = {"Noto Sans Tai Viet"};
    static const std::vector<std::string_view> tamil = {"Noto Sans Tamil"};
    static const std::vector<std::string_view> telugu = {"Noto Sans Telugu"};
    static const std::vector<std::string_view> thaana = {"Noto Sans Thaana"};
    static const std::vector<std::string_view> thai = {"Noto Sans Thai"};
    static const std::vector<std::string_view> tibetan = {"Noto Serif Tibetan"};
    static const std::vector<std::string_view> tifinagh = {"Noto Sans Tifinagh"};
    static const std::vector<std::string_view> vai = {"Noto Sans Vai"};
    static const std::vector<std::string_view> yi = {"Noto Sans Yi", "Noto Sans CJK SC"};

    switch (script) {
        case tag("adlm"): return adlam;
        case tag("arab"): return arabic;
        case tag("armn"): return armenian;
        case tag("beng"): return bengali;
        case tag("bopo"): return han;
        case tag("brai"): return braille;
        case tag("buhd"): return buhid;
        case tag("cakm"): return chakma;
        case tag("cher"): return cherokee;
        case tag("dsrt"): return deseret;
        case tag("deva"): return devanagari;
        case tag("ethi"): return ethiopic;
        case tag("geor"): return georgian;
        case tag("goth"): return gothic;
        case tag("gran"): return grantha;
        case tag("gujr"): return gujarati;
        case tag("guru"): return gurmukhi;
        case tag("hani"): return han;
        case tag("hang"): return hangul;
        case tag("hano"): return hanunoo;
        case tag("hebr"): return hebrew;
        case tag("hira"): return han_ja;
        case tag("java"): return javanese;
        case tag("knda"): return kannada;
        case tag("kana"): return han_ja;
        case tag("khmr"): return khmer;
        case tag("laoo"): return lao;
        case tag("mlym"): return malayalam;
        case tag("mong"): return mongolian;
        case tag("mymr"): return myanmar;
        case tag("orya"): return oriya;
        case tag("runr"): return runic;
        case tag("sinh"): return sinhala;
        case tag("syrc"): return syriac;
        case tag("tglg"): return tagalog;
        case tag("tagb"): return tagbanwa;
        case tag("tale"): return tai_le;
        case tag("lana"): return tai_tham;
        case tag("tavt"): return tai_viet;
        case tag("taml"): return tamil;
        case tag("telu"): return telugu;
        case tag("thaa"): return thaana;
        case tag("thai"): return thai;
        case tag("tibt"): return tibetan;
        case tag("tfng"): return tifinagh;
        case tag("vai "): return vai;
        case tag("yi  "): return yi;
        default: return none;
    }
}

// --- Script classification (ICU) --------------------------------------------

std::uint32_t script_of(std::uint32_t cp) {
    // Map UScriptCode to the OpenType-style tags the fallback table uses.
    const UScriptCode code = uscript_getScript(static_cast<UChar32>(cp), nullptr);
    switch (code) {
        case USCRIPT_ADLAM: return tag("adlm");
        case USCRIPT_ARABIC: return tag("arab");
        case USCRIPT_ARMENIAN: return tag("armn");
        case USCRIPT_BENGALI: return tag("beng");
        case USCRIPT_BOPOMOFO: return tag("bopo");
        case USCRIPT_BRAILLE: return tag("brai");
        case USCRIPT_BUHID: return tag("buhd");
        case USCRIPT_CHAKMA: return tag("cakm");
        case USCRIPT_CHEROKEE: return tag("cher");
        case USCRIPT_DESERET: return tag("dsrt");
        case USCRIPT_DEVANAGARI: return tag("deva");
        case USCRIPT_ETHIOPIC: return tag("ethi");
        case USCRIPT_GEORGIAN: return tag("geor");
        case USCRIPT_GOTHIC: return tag("goth");
        case USCRIPT_GRANTHA: return tag("gran");
        case USCRIPT_GUJARATI: return tag("gujr");
        case USCRIPT_GURMUKHI: return tag("guru");
        case USCRIPT_HAN: return tag("hani");
        case USCRIPT_HANGUL: return tag("hang");
        case USCRIPT_HANUNOO: return tag("hano");
        case USCRIPT_HEBREW: return tag("hebr");
        case USCRIPT_HIRAGANA: return tag("hira");
        case USCRIPT_JAVANESE: return tag("java");
        case USCRIPT_KANNADA: return tag("knda");
        case USCRIPT_KATAKANA: return tag("kana");
        case USCRIPT_KHMER: return tag("khmr");
        case USCRIPT_LAO: return tag("laoo");
        case USCRIPT_MALAYALAM: return tag("mlym");
        case USCRIPT_MONGOLIAN: return tag("mong");
        case USCRIPT_MYANMAR: return tag("mymr");
        case USCRIPT_ORIYA: return tag("orya");
        case USCRIPT_RUNIC: return tag("runr");
        case USCRIPT_SINHALA: return tag("sinh");
        case USCRIPT_SYRIAC: return tag("syrc");
        case USCRIPT_TAGALOG: return tag("tglg");
        case USCRIPT_TAGBANWA: return tag("tagb");
        case USCRIPT_TAI_LE: return tag("tale");
        case USCRIPT_LANNA: return tag("lana");
        case USCRIPT_TAI_VIET: return tag("tavt");
        case USCRIPT_TAMIL: return tag("taml");
        case USCRIPT_TELUGU: return tag("telu");
        case USCRIPT_THAANA: return tag("thaa");
        case USCRIPT_THAI: return tag("thai");
        case USCRIPT_TIBETAN: return tag("tibt");
        case USCRIPT_TIFINAGH: return tag("tfng");
        case USCRIPT_VAI: return tag("vai ");
        case USCRIPT_YI: return tag("yi  ");
        default: return 0;
    }
}

}  // namespace fluido::text
