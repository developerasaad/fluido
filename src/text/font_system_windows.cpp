// Font discovery on Windows through DirectWrite, mirroring fontdb's
// DirectWrite backend: system font collection with families, weights and
// monospace flags.

#include "font_system.hpp"

#include <dwrite.h>
#include <windows.h>

#include <algorithm>
#include <cstring>

namespace fluido::text {

namespace {

template <typename T>
struct Com {
    T* ptr = nullptr;
    ~Com() {
        if (ptr) ptr->Release();
    }
    T* operator->() const { return ptr; }
};

}  // namespace

void discover_system_fonts(std::vector<FaceInfo>& faces, std::uint32_t& next_id) {
    Com<IDWriteFactory> factory;
    if (FAILED(DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(&factory.ptr)))) {
        return;
    }
    Com<IDWriteFontCollection> collection;
    if (FAILED(factory->GetSystemFontCollection(&collection.ptr, FALSE))) return;
    const std::uint32_t family_count = collection->GetFontFamilyCount();
    for (std::uint32_t f = 0; f < family_count; ++f) {
        Com<IDWriteFontFamily> family;
        if (FAILED(collection->GetFontFamily(f, &family.ptr))) continue;
        Com<IDWriteLocalizedStrings> names;
        if (FAILED(family->GetFamilyNames(&names.ptr))) continue;

        const auto string_at = [&](std::uint32_t index) {
            std::wstring wide;
            wchar_t buffer[256];
            std::uint32_t len = 0;
            if (SUCCEEDED(names->GetStringLength(index, &len)) && len < sizeof(buffer) / sizeof(wchar_t)
                && SUCCEEDED(names->GetString(index, buffer, len + 1))) {
                wide = buffer;
            }
            if (wide.empty()) return std::string();
            const int size = WideCharToMultiByte(
                CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
            std::string out(static_cast<std::size_t>(size), '\0');
            WideCharToMultiByte(
                CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), out.data(), size, nullptr,
                nullptr);
            return out;
        };
        std::vector<std::string> family_names;
        family_names.push_back(string_at(0));
        for (std::uint32_t l = 1, n = names->GetCount(); l < n; ++l) {
            family_names.push_back(string_at(l));
        }

        const std::uint32_t face_count = family->GetFontCount();
        for (std::uint32_t i = 0; i < face_count; ++i) {
            Com<IDWriteFont> font;
            if (FAILED(family->GetFont(i, &font.ptr))) continue;
            FaceInfo info;
            for (const std::string& name : family_names) {
                info.families.push_back(name);
            }
            Com<IDWriteLocalizedStrings> face_names;
            if (SUCCEEDED(font->GetFaceNames(&face_names.ptr))) {
                wchar_t buffer[256];
                std::uint32_t len = 0;
                if (SUCCEEDED(face_names->GetStringLength(0, &len))
                    && len < sizeof(buffer) / sizeof(wchar_t)
                    && SUCCEEDED(face_names->GetString(0, buffer, len + 1))) {
                    const int size = WideCharToMultiByte(
                        CP_UTF8, 0, buffer, static_cast<int>(len), nullptr, 0, nullptr, nullptr);
                    std::string out(static_cast<std::size_t>(size), '\0');
                    WideCharToMultiByte(
                        CP_UTF8, 0, buffer, static_cast<int>(len), out.data(), size, nullptr,
                        nullptr);
                    info.families.push_back(std::move(out));
                }
            }
            const DWRITE_FONT_WEIGHT w = font->GetWeight();
            info.weight = static_cast<std::uint16_t>(w);
            info.monospaced = font->IsMonospacedFont() != FALSE;
            Com<IDWriteFontFile> file;
            Com<IDWriteLocalFontFileLoader> loader;
            const void* key = nullptr;
            std::uint32_t key_size = 0;
            if (SUCCEEDED(font->GetFontFile(&file.ptr)) && file.ptr
                && SUCCEEDED(file.ptr->GetReferenceKey(&key, &key_size))
                && SUCCEEDED(file.ptr->GetLoader(
                       reinterpret_cast<IDWriteFontFileLoader**>(&loader.ptr)))
                && loader.ptr) {
                wchar_t path[MAX_PATH];
                if (SUCCEEDED(loader.ptr->GetFilePathFromKey(key, key_size, path, MAX_PATH))) {
                    const int size = WideCharToMultiByte(
                        CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
                    if (size > 1) {
                        info.path.resize(static_cast<std::size_t>(size - 1));
                        WideCharToMultiByte(
                            CP_UTF8, 0, path, -1, info.path.data(), size, nullptr, nullptr);
                    }
                }
            }
            if (info.path.empty()) continue;
            const std::string primary = info.families.front();
            info.emoji = primary.find("Emoji") != std::string::npos;
            info.id = next_id++;
            faces.push_back(std::move(info));
        }
    }
}

}  // namespace fluido::text
