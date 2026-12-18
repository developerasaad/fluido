// Font discovery on macOS through CoreText, mirroring fontdb's CoreText
// backend: available fonts with families, weights and monospace flags.
// Compiled as Objective-C++.

#include "font_system.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreText/CoreText.h>

#include <algorithm>

namespace fluido::text {

namespace {

std::string cf_to_string(CFStringRef ref) {
    if (!ref) return {};
    const CFIndex length = CFStringGetLength(ref);
    if (const char* fast = CFStringGetCStringPtr(ref, kCFStringEncodingUTF8)) {
        return fast;
    }
    std::string out;
    out.resize(static_cast<std::size_t>(CFStringGetMaximumSizeForEncoding(length, kCFStringEncodingUTF8)));
    CFIndex used = 0;
    if (CFStringGetBytes(
            ref, CFRangeMake(0, length), kCFStringEncodingUTF8, '?', FALSE,
            reinterpret_cast<UInt8*>(out.data()), static_cast<CFIndex>(out.size()), &used)) {
        out.resize(static_cast<std::size_t>(used));
        return out;
    }
    return {};
}

}  // namespace

void discover_system_fonts(std::vector<FaceInfo>& faces, std::uint32_t& next_id) {
    CFArrayRef descriptors = CTFontCollectionCreateFromAvailableFonts(nullptr);
    if (!descriptors) return;
    const CFIndex count = CFArrayGetCount(descriptors);
    for (CFIndex i = 0; i < count; ++i) {
        CTFontDescriptorRef descriptor =
            static_cast<CTFontDescriptorRef>(CFArrayGetValueAtIndex(descriptors, i));
        CTFontRef font = CTFontCreateWithFontDescriptor(descriptor, 0.0, nullptr);
        if (!font) continue;
        FaceInfo info;
        // All localizations of the family name, as fontdb keeps them.
        CFArrayRef family_names = static_cast<CFArrayRef>(
            CTFontDescriptorCopyLocalizedName(descriptor, kCTFontFamilyNameKey));
        if (family_names) {
            const CFIndex n = CFArrayGetCount(family_names);
            for (CFIndex k = 0; k < n; ++k) {
                CFStringRef name = static_cast<CFStringRef>(CFArrayGetValueAtIndex(family_names, k));
                std::string s = cf_to_string(name);
                if (!s.empty()
                    && std::find(info.families.begin(), info.families.end(), s) == info.families.end()) {
                    info.families.push_back(std::move(s));
                }
            }
            CFRelease(family_names);
        }
        if (info.families.empty()) {
            info.families.push_back(cf_to_string(CTFontCopyFamilyName(font)));
        }
        info.families.push_back(cf_to_string(CTFontCopyFullName(font)));
        const CTFontSymbolicTraits traits = CTFontGetSymbolicTraits(font);
        info.monospaced = (traits & kCTFontTraitMonoSpace) != 0;
        info.weight = 400;
        if ((traits & kCTFontTraitBold) != 0) info.weight = 700;
        CFNumberRef weight_ref = static_cast<CFNumberRef>(
            CTFontDescriptorCopyAttribute(descriptor, kCTFontWeightAttribute));
        if (weight_ref) {
            // Normalize the -1..1 AppKit weight to a CSS weight.
            double w = 0.0;
            if (CFNumberGetValue(weight_ref, kCFNumberDoubleType, &w)) {
                if (w <= -0.8) info.weight = 100;
                else if (w <= -0.6) info.weight = 200;
                else if (w <= -0.4) info.weight = 300;
                else if (w <= -0.1) info.weight = 400;
                else if (w <= 0.1) info.weight = 400;
                else if (w <= 0.25) info.weight = 500;
                else if (w <= 0.4) info.weight = 600;
                else if (w <= 0.6) info.weight = 700;
                else if (w <= 0.8) info.weight = 800;
                else info.weight = 900;
            }
            CFRelease(weight_ref);
        }
        CFURLRef url = static_cast<CFURLRef>(
            CTFontDescriptorCopyAttribute(descriptor, kCTFontURLAttribute));
        if (url) {
            CFStringRef path = CFURLCopyFileSystemPath(url, kCFURLPOSIXPathStyle);
            info.path = cf_to_string(path);
            if (path) CFRelease(path);
            CFRelease(url);
        }
        CFRelease(font);
        if (info.path.empty() || info.families.empty()) continue;
        const std::string& primary = info.families.front();
        info.emoji = primary.find("Emoji") != std::string::npos;
        info.id = next_id++;
        faces.push_back(std::move(info));
    }
    CFRelease(descriptors);
}

}  // namespace fluido::text
