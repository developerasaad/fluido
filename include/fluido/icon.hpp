// Built in icon set, drawn as vector paths on a 24 by 24 grid and rasterized
// on demand at the exact pixel size in use.

#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace fluido {

/// An icon of the built in set. Draw it with `Painter::icon` or on a button.
enum class Icon {
    Check,
    Close,
    Plus,
    Minus,
    ChevronRight,
    ChevronLeft,
    ChevronDown,
    ChevronUp,
    ChevronsUpDown,
    Search,
    Home,
    Grid,
    Play,
    Pause,
    Forward,
    Backward,
    Heart,
    Star,
    Bell,
    User,
    Gear,
    Ellipsis,
    Share,
    Copy,
    Trash,
    Pencil,
    Folder,
    Camera,
    Photo,
    Music,
    Phone,
    Mail,
    Sun,
    Moon,
    Wifi,
    Bluetooth,
    Plane,
    Volume,
    Eye,
    Info,
    Warning,
    Flash,
    Download,
    Link,
    Sliders,
    Drop,
    Layers,
    Keyboard,
    Palette,
    Window,
    Calendar,
};

/// Every icon, in the order they are defined.
std::span<const Icon> all_icons();

/// Returns the name, such as `"Plus"`. Buttons with only an icon use it as
/// their label for screen readers.
std::string_view icon_name(Icon icon);

/// (Internal) rasterizes the icon to `px` by `px` coverage bytes.
/// Returns (data, width, height).
struct IconRaster {
    std::vector<std::uint8_t> data;
    std::uint32_t w;
    std::uint32_t h;
};
IconRaster rasterize_icon(Icon icon, std::uint32_t px);

}  // namespace fluido
