// Generated wallpapers and cover art, so the showcase ships without images.
// Port of examples/showcase/src/art.rs.

#include "art.hpp"

#include <fluido/color.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>

namespace fluido::showcase {

namespace {

using V3 = std::array<float, 3>;

V3 mix(const V3& a, const V3& b, float t) {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}

V3 hex(std::uint32_t v) {
    return {
        static_cast<float>((v >> 16) & 255) / 255.0f,
        static_cast<float>((v >> 8) & 255) / 255.0f,
        static_cast<float>(v & 255) / 255.0f};
}

float smooth(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

V3 ramp(const V3* stops, std::size_t count, float t) {
    t = std::clamp(t, 0.0f, 0.9999f) * static_cast<float>(count - 1);
    const std::size_t i = static_cast<std::size_t>(t);
    return mix(stops[i], stops[i + 1], smooth(0.0f, 1.0f, std::fmod(t, 1.0f)));
}

V3 shade(Kind kind, float x, float y) {
    switch (kind) {
        case Kind::Dunes: {
            const V3 stops[] = {
                hex(0x7FB8F0), hex(0xBFD9F2), hex(0xF8D9B4), hex(0xF5A66B)};
            V3 c = ramp(stops, 4, y * 1.5f);
            const float sx = x - 1.12f;
            const float sy = y - 0.30f;
            const float r = std::sqrt(sx * sx + sy * sy);
            c = mix(c, hex(0xFFF3DA), 1.0f - smooth(0.085f, 0.092f, r));
            c = mix(c, hex(0xFFE0B0), (1.0f - smooth(0.08f, 0.45f, r)) * 0.5f);
            const std::pair<V3, V3> pal[] = {
                {hex(0xE98A4E), hex(0xC75B39)},
                {hex(0xD9663D), hex(0x9E3A37)},
                {hex(0xB5433B), hex(0x6E2A40)},
                {hex(0x7C2E47), hex(0x3A1B3F)},
            };
            for (std::size_t i = 0; i < 4; ++i) {
                const float f = static_cast<float>(i);
                const float h = 0.46f + f * 0.135f
                    + 0.060f * std::sin(x * (2.1f + f * 0.6f) + f * 1.9f)
                    + 0.022f * std::cos(x * (5.3f - f * 0.5f) + f * 0.7f);
                if (y > h) {
                    const float d = std::clamp((y - h) * 3.2f, 0.0f, 1.0f);
                    const float ridge = smooth(0.012f, 0.0f, y - h);
                    const float rip =
                        0.5f
                        + 0.5f * std::sin((y - h) * 120.0f + std::sin(x * 9.0f + f) * 3.0f);
                    V3 k = mix(pal[i].first, pal[i].second, d);
                    k = mix(k, pal[i].first, rip * 0.10f * (1.0f - d));
                    c = mix(k, hex(0xFFD2A0), ridge * 0.5f);
                }
            }
            return c;
        }
        case Kind::Aurora: {
            const V3 stops[] = {hex(0x040714), hex(0x0A1430), hex(0x13204A), hex(0x0A0F26)};
            V3 c = ramp(stops, 4, y);
            for (int i = 0; i < 4; ++i) {
                const float f = static_cast<float>(i);
                const float wave = 0.34f + f * 0.07f
                    + 0.10f * std::sin(x * (1.8f + f * 0.7f) + f * 2.1f)
                    + 0.04f * std::sin(x * 6.1f + f);
                const float d = y - wave;
                const float glow = d > 0.0f ? std::exp(-d * 5.0f) : std::exp(d * 26.0f);
                const float streak =
                    0.72f
                    + 0.28f
                        * (std::sin(x * 38.0f + f * 7.0f) * std::cos(x * 17.0f));
                const V3 cols[] = {
                    hex(0x35F0A6), hex(0x2BC4F5), hex(0x9A5BFF), hex(0xFF5AA8)};
                c = mix(c, cols[i], glow * streak * 0.55f);
            }
            const float gx = x * 46.0f;
            const float gy = y * 46.0f;
            const float sx = std::floor(gx);
            const float sy = std::floor(gy);
            const auto h = [&](float k) {
                return std::abs(
                    std::fmod(std::sin(sx * 127.1f + sy * 311.7f + k) * 43758.547f, 1.0f));
            };
            if (h(0.0f) > 0.72f && y < 0.62f) {
                const float ox = 0.2f + 0.6f * h(1.0f);
                const float oy = 0.2f + 0.6f * h(2.0f);
                const float d =
                    std::sqrt((gx - sx - ox) * (gx - sx - ox) + (gy - sy - oy) * (gy - sy - oy));
                const float r = 0.03f + 0.05f * h(3.0f);
                c = mix(
                    c, {1.0f, 1.0f, 1.0f},
                    smooth(r, r * 0.3f, d) * (0.35f + 0.6f * h(4.0f)));
            }
            const float m =
                0.80f + 0.06f * std::sin(x * 4.0f) + 0.03f * std::sin(x * 11.0f + 1.0f);
            if (y > m) {
                c = mix(hex(0x070A18), hex(0x02030A), (y - m) * 5.0f);
            }
            return c;
        }
        case Kind::Petals: {
            const V3 stops[] = {hex(0xFDF2F6), hex(0xF9D5E5), hex(0xDCCBF5), hex(0xBFE0F7)};
            V3 c = ramp(stops, 4, (x * 0.5f + y) * 0.62f);
            struct Flower {
                float fx, fy, fr;
                std::uint32_t a, b;
            };
            const Flower flowers[] = {
                {0.28f, 0.24f, 0.30f, 0xFF5C8A, 0xFFC2D6},
                {1.22f, 0.20f, 0.27f, 0x7A5CFF, 0xD3C4FF},
                {0.80f, 0.62f, 0.34f, 0xFF8A3D, 0xFFE0A8},
                {0.16f, 0.86f, 0.26f, 0x18A0D8, 0xB5EBFF},
                {1.42f, 0.80f, 0.33f, 0xF0386B, 0xFFB0B8},
                {0.62f, 0.10f, 0.15f, 0xFFC531, 0xFFF0B8},
                {1.02f, 0.94f, 0.18f, 0x2BB673, 0xC4F5D6},
            };
            for (std::size_t i = 0; i < 7; ++i) {
                const Flower& fl = flowers[i];
                const float dx = x - fl.fx;
                const float dy = y - fl.fy;
                const float r = std::sqrt(dx * dx + dy * dy) / fl.fr;
                const float ang = std::atan2(dy, dx) + static_cast<float>(i);
                const float petal =
                    0.66f + 0.34f * std::pow(std::abs(std::cos(ang * 2.5f)), 0.55f);
                const float k = r / petal;
                if (k < 1.0f) {
                    const float vein = 0.5f + 0.5f * std::sin(ang * 30.0f);
                    const V3 col = mix(
                        hex(fl.a), hex(fl.b), smooth(0.15f, 1.0f, k) * 0.9f + vein * 0.06f);
                    c = mix(c, col, smooth(1.0f, 0.97f, k));
                }
                if (r < 0.17f) {
                    c = mix(hex(0xFFD84A), hex(0xD08A12), smooth(0.06f, 0.17f, r));
                }
            }
            return c;
        }
        case Kind::Ribbons: {
            V3 c = mix(hex(0x8A8278), hex(0x5E5750), y);
            for (int i = 0; i < 7; ++i) {
                const float f = static_cast<float>(i);
                const float path = -0.1f + f * 0.19f
                    + 0.17f * std::sin(x * (2.2f + 0.25f * f) + f * 1.7f)
                    + 0.05f * std::cos(x * 5.0f + f * 2.0f);
                const float w = 0.052f + 0.016f * std::sin(x * 3.0f + f);
                const float d = (y - path) / w;
                if (std::abs(d) < 1.0f) {
                    const float s = std::sqrt(1.0f - d * d);
                    const float hl = std::max(0.0f, 1.0f - (d + 0.45f) / 0.16f * (d + 0.45f) / 0.16f)
                            * 0.75f
                        + std::max(0.0f, 1.0f - (d - 0.62f) / 0.10f * (d - 0.62f) / 0.10f) * 0.35f;
                    const V3 k = mix(hex(0x060606), hex(0x2A2A2C), s * 0.6f);
                    c = mix(
                        c, mix(k, {0.92f, 0.92f, 0.92f}, hl), smooth(1.0f, 0.96f, std::abs(d)));
                } else if (d > 1.0f && d < 2.2f) {
                    c = mix(c, {0.0f, 0.0f, 0.0f}, (2.2f - d) / 1.2f * 0.28f);
                }
            }
            return c;
        }
        case Kind::Grid: {
            const float n = 16.0f;
            const float gx = x * n;
            const float gy = y * n;
            const bool on =
                static_cast<std::int32_t>(std::floor(gx) + std::floor(gy)) % 2 == 0;
            const V3 base = on ? hex(0xF7F7F9) : hex(0xE3E5EA);
            const float hue_t = std::fmod(std::floor(gx) * 0.071f + std::floor(gy) * 0.113f, 1.0f);
            const Color hue = Color::from_hsv(hue_t, 0.75f, 0.95f);
            const float fx = std::fmod(gx, 1.0f) - 0.5f;
            const float fy = std::fmod(gy, 1.0f) - 0.5f;
            const float r = std::sqrt(fx * fx + fy * fy);
            V3 c = base;
            if (on) {
                c = mix(
                    c, {hue.r, hue.g, hue.b}, smooth(0.30f, 0.28f, r));
            }
            const float line = std::max(std::abs(fx), std::abs(fy));
            return mix(c, hex(0x2A2F3A), smooth(0.485f, 0.497f, line) * 0.7f);
        }
        case Kind::Plain:
            return hex(0xD9D9D9);
    }
    return hex(0xD9D9D9);
}

}  // namespace

const Wallpaper WALLPAPERS[] = {
    Wallpaper{"Dunes", false, Kind::Dunes},
    Wallpaper{"Petals", false, Kind::Petals},
    Wallpaper{"Aurora", true, Kind::Aurora},
    Wallpaper{"Ribbons", true, Kind::Ribbons},
    Wallpaper{"Grid", false, Kind::Grid},
    Wallpaper{"Plain", false, Kind::Plain},
};

std::size_t wallpaper_count() {
    return sizeof(WALLPAPERS) / sizeof(WALLPAPERS[0]);
}

std::vector<std::uint8_t> Wallpaper::render(std::uint32_t w, std::uint32_t h) const {
    // RGBA pixels, 3:2. Uses all cores.
    std::vector<std::uint8_t> out(static_cast<std::size_t>(w) * h * 4, 255);
    const unsigned n = std::max(std::thread::hardware_concurrency(), 4u);
    const std::size_t rows = (static_cast<std::size_t>(h) + n - 1) / n;
    std::vector<std::thread> workers;
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t y0 = i * rows;
        const std::size_t y1 = std::min(y0 + rows, static_cast<std::size_t>(h));
        if (y0 >= y1) {
            break;
        }
        workers.emplace_back([this, w, h, y0, y1, &out]() {
            for (std::size_t y = y0; y < y1; ++y) {
                for (std::uint32_t px_x = 0; px_x < w; ++px_x) {
                    const std::size_t j = (static_cast<std::size_t>(y) * w + px_x) * 4;
                    const V3 c = shade(
                        kind, static_cast<float>(px_x) / static_cast<float>(h),
                        static_cast<float>(y) / static_cast<float>(h));
                    for (int k = 0; k < 3; ++k) {
                        out[j + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(
                            std::clamp(c[k], 0.0f, 1.0f) * 255.0f + 0.5f);
                    }
                }
            }
        });
    }
    for (std::thread& worker : workers) {
        worker.join();
    }
    return out;
}

std::vector<std::uint8_t> cover(std::size_t i, std::uint32_t n) {
    const float f = static_cast<float>(i);
    const Color a = Color::from_hsv(f * 0.137f + 0.92f, 0.72f, 0.95f);
    const Color b = Color::from_hsv(f * 0.137f + 0.08f, 0.80f, 0.55f);
    const Color d = Color::from_hsv(f * 0.137f + 0.45f, 0.65f, 0.98f);
    const auto v = [](const Color& c) {
        return V3{c.r, c.g, c.b};
    };
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(n) * n * 4);
    for (std::uint32_t py = 0; py < n; ++py) {
        for (std::uint32_t px = 0; px < n; ++px) {
            const float x = static_cast<float>(px) / static_cast<float>(n);
            const float y = static_cast<float>(py) / static_cast<float>(n);
            V3 c = mix(v(a), v(b), std::clamp(x * 0.4f + y * 0.8f, 0.0f, 1.0f));
            switch (i % 4) {
                case 0: {
                    const float r =
                        std::sqrt((x - 0.5f) * (x - 0.5f) + (y - 0.46f) * (y - 0.46f));
                    c = mix(c, v(d), smooth(0.285f, 0.275f, r));
                    const float s = 0.5f + 0.5f * std::sin(y * 60.0f);
                    c = mix(
                        c, v(b),
                        smooth(0.285f, 0.275f, r) * smooth(0.45f, 0.8f, y)
                            * smooth(0.4f, 0.6f, s));
                    break;
                }
                case 1: {
                    const float w = (y + 0.07f * std::sin(x * 9.0f + f)) * 7.0f;
                    c = mix(
                        c, v(d),
                        smooth(0.45f, 0.55f, std::abs(std::fmod(w, 1.0f) - 0.5f) * 2.0f) * 0.8f);
                    break;
                }
                case 2: {
                    const float r =
                        std::sqrt((x - 0.2f) * (x - 0.2f) + (y - 0.95f) * (y - 0.95f));
                    const float k = std::fmod(r * 8.0f, 1.0f);
                    c = mix(c, v(d), smooth(0.5f, 0.56f, k) * smooth(1.0f, 0.94f, k) * 0.9f);
                    break;
                }
                default: {
                    const float t = std::abs(x - y);
                    c = mix(c, v(d), smooth(0.22f, 0.20f, t));
                    c = mix(
                        c, {1.0f, 1.0f, 1.0f},
                        smooth(0.06f, 0.05f, std::abs(x + y - 1.0f)) * 0.9f);
                    break;
                }
            }
            for (const float k : c) {
                out.push_back(static_cast<std::uint8_t>(std::clamp(k, 0.0f, 1.0f) * 255.0f + 0.5f));
            }
            out.push_back(255);
        }
    }
    return out;
}

}  // namespace fluido::showcase
