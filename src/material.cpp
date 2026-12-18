#include <fluido/material.hpp>

#include <cmath>

namespace fluido {

namespace {

/// Rust `f32::clamp`.
inline float clamp(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

/// Builds a preset the way rust-glass's `..Material::REGULAR` does: start
/// from `base`, apply the patch, keep everything else.
template <typename Patch>
Material preset(const Material& base, Patch&& patch) {
    Material m = base;
    patch(m);
    return m;
}

}  // namespace

// --- Corner ---------------------------------------------------------------

std::pair<Vec2, float> Corner::resolve(const Vec2& size) const {
    const Vec2 half = Vec2::splat((size.x < size.y ? size.x : size.y) * 0.5f);
    switch (kind) {
        case Kind::Capsule: {
            // Extend the curve along the long side for a smooth transition.
            Vec2 r = half * 1.16f;
            r = r.min(size * 0.5f);
            // Nearly square shapes stay circles.
            const float short_side = size.x < size.y ? size.x : size.y;
            const float long_side = size.x > size.y ? size.x : size.y;
            const float short_clamped = short_side > 0.1f ? short_side : 0.1f;
            const float k = clamp((long_side / short_clamped - 1.0f), 0.0f, 0.3f) / 0.3f;
            return {half.lerp(r, k), fluido::lerp(2.0f, 2.18f, k)};
        }
        case Kind::Stretched: {
            const auto [r, n] = capsule().resolve(base);
            (void)n;
            const float bx = base.x > 0.1f ? base.x : 0.1f;
            const float by = base.y > 0.1f ? base.y : 0.1f;
            return {vec2(r.x * size.x / bx, r.y * size.y / by), power};
        }
        case Kind::Radius: {
            const float r = radius;
            // A superellipse of extent 1.35r and exponent 2.83 touches a
            // circle of radius r on the diagonal.
            const float want = r * 1.35f;
            const float room = (half.x - r) > 0.0f ? (half.x - r) : 0.0f;
            const float denom = (want - r) > 0.01f ? (want - r) : 0.01f;
            const float k = clamp(room / denom, 0.0f, 1.0f);
            const float inner = r < half.x ? r : half.x;
            const float base = fluido::lerp(inner, want, k);
            return {Vec2::splat(base > 0.01f ? base : 0.01f), fluido::lerp(2.0f, 2.83f, k)};
        }
        case Kind::Circular: {
            const float r = radius < half.x ? radius : half.x;
            return {Vec2::splat(r), 2.0f};
        }
    }
    return {Vec2::splat(0.0f), 2.0f};
}

// --- Material presets ------------------------------------------------------

const Material Material::REGULAR = [] {
    Material m;
    m.refraction = 17.0f;
    m.depth = 13.0f;
    m.outer_refraction = 3.0f;
    m.outer_depth = 4.0f;
    m.pinch = 0.0f;
    m.pinch_width = 20.0f;
    m.sideways = 0.0f;
    m.dispersion = 0.10f;
    m.corner_dispersion = 0.0f;
    m.blur = 4.2f;
    m.magnify = 1.0f;
    m.light_range = {0.62f, 1.0f};
    m.dark_range = {0.06f, 0.52f};
    m.saturation = 1.45f;
    m.rim = 0.75f;
    m.rim_width = 0.8f;
    m.rim_base = 0.34f;
    m.dark_edge = 0.22f;
    m.light_spill = 0.18f;
    m.inner_glow = 0.16f;
    m.inner_shadow = 0.05f;
    m.shadow = 0.16f;
    m.shadow_radius = 16.0f;
    m.shadow_y = 6.0f;
    m.shadow_tint = 0.35f;
    m.tint = std::nullopt;
    m.tint_follow = 1.0f;
    m.glass_tint_response = 1.0f;
    m.liquidity = 0.5f;
    return m;
}();

const Material Material::CLEAR = preset(Material::REGULAR, [](Material& m) {
    m.refraction = 24.0f;
    m.depth = 18.0f;
    m.outer_refraction = 4.0f;
    m.outer_depth = 4.0f;
    m.dispersion = 0.20f;
    m.blur = 0.5f;
    m.light_range = {0.10f, 1.0f};
    m.dark_range = {0.04f, 0.92f};
    m.saturation = 1.25f;
    m.rim = 0.85f;
    m.inner_glow = 0.12f;
    m.inner_shadow = 0.07f;
});

const Material Material::THICK = preset(Material::REGULAR, [](Material& m) {
    m.refraction = 34.0f;
    m.depth = 26.0f;
    m.outer_refraction = 4.0f;
    m.outer_depth = 5.0f;
    m.dispersion = 0.10f;
    m.blur = 11.0f;
    m.light_range = {0.68f, 1.0f};
    m.dark_range = {0.09f, 0.44f};
    m.saturation = 1.6f;
    m.shadow = 0.26f;
    m.shadow_radius = 34.0f;
    m.shadow_y = 14.0f;
    m.light_spill = 0.26f;
    m.inner_glow = 0.10f;
});

const Material Material::LENS = preset(Material::REGULAR, [](Material& m) {
    m.refraction = 20.0f;
    m.depth = 9.4f;
    m.outer_refraction = 6.0f;
    m.outer_depth = 1.6f;
    m.dispersion = 0.17f;
    m.blur = 0.0f;
    m.light_range = {0.15f, 1.0f};
    m.dark_range = {0.06f, 1.0f};
    m.saturation = 1.06f;
    m.rim = 1.0f;
    m.rim_width = 0.75f;
    m.rim_base = 0.06f;
    m.dark_edge = 0.92f;
    m.light_spill = 0.0f;
    m.inner_glow = 0.20f;
    m.inner_shadow = 0.09f;
    m.shadow = 0.17f;
    m.shadow_radius = 9.0f;
    m.shadow_y = 5.0f;
    m.shadow_tint = 0.95f;
    m.glass_tint_response = 0.0f;
});

const Material Material::BLOB = preset(Material::LENS, [](Material& m) {
    m.refraction = 24.0f;
    m.depth = 8.0f;
    m.outer_refraction = 0.0f;
    m.outer_depth = 2.0f;
    m.pinch = 6.0f;
    m.pinch_width = 26.0f;
    m.dispersion = 1.2f;
    m.corner_dispersion = 0.3f;
    m.light_range = {0.0f, 1.0f};
    m.dark_range = {0.0f, 1.0f};
    m.saturation = 1.05f;
    m.rim = 0.55f;
    m.rim_width = 0.6f;
    m.rim_base = 0.12f;
    m.dark_edge = 0.0f;
    m.inner_glow = 0.05f;
    m.inner_shadow = 0.0f;
    m.shadow = 0.13f;
    m.shadow_radius = 11.0f;
    m.shadow_y = 5.0f;
    m.shadow_tint = 0.2f;
});

const Material Material::BLOB_LABELS = preset(Material::BLOB, [](Material& m) {
    m.refraction = 23.0f;
    m.depth = 16.0f;
    m.outer_refraction = 0.0f;
    m.pinch = 0.0f;
    m.sideways = 0.5f;
    m.dispersion = 0.18f;
    m.corner_dispersion = 0.0f;
    m.saturation = 1.0f;
    m.inner_glow = 0.0f;
    m.shadow = 0.0f;
});

// --- Material --------------------------------------------------------------

Material Material::blur_only(float radius) {
    return preset(Material::REGULAR, [radius](Material& m) {
        m.refraction = 0.0f;
        m.depth = 0.1f;
        m.outer_refraction = 0.0f;
        m.outer_depth = 0.1f;
        m.pinch = 0.0f;
        m.dispersion = 0.0f;
        m.corner_dispersion = 0.0f;
        m.blur = radius;
        m.magnify = 1.0f;
        m.light_range = {0.0f, 1.0f};
        m.dark_range = {0.0f, 1.0f};
        m.saturation = 1.0f;
        m.rim = 0.0f;
        m.rim_base = 0.0f;
        m.dark_edge = 0.0f;
        m.light_spill = 0.0f;
        m.inner_glow = 0.0f;
        m.inner_shadow = 0.0f;
        m.shadow = 0.0f;
        m.shadow_radius = 0.0f;
        m.shadow_y = 0.0f;
        m.shadow_tint = 0.0f;
        m.tint = std::nullopt;
        m.glass_tint_response = 0.0f;
    });
}

Material Material::tinted(Color color) const {
    Material m = *this;
    m.tint = color;
    return m;
}

Material Material::scaled(float k) const {
    Material m = *this;
    m.refraction *= k;
    m.depth *= k;
    m.outer_refraction *= k;
    m.outer_depth *= k;
    m.pinch *= k;
    m.pinch_width *= k;
    m.rim_width *= std::sqrt(k > 1.0f ? k : 1.0f);
    m.shadow_radius *= k;
    m.shadow_y *= k;
    return m;
}

Material Material::lerp(const Material& o, float t) const {
    const auto l = [t](float a, float b) { return fluido::lerp(a, b, t); };
    const auto l2 = [&l](const std::pair<float, float>& a, const std::pair<float, float>& b) {
        return std::pair<float, float>{l(a.first, b.first), l(a.second, b.second)};
    };
    Material m;
    m.refraction = l(refraction, o.refraction);
    m.depth = l(depth, o.depth);
    m.outer_refraction = l(outer_refraction, o.outer_refraction);
    m.outer_depth = l(outer_depth, o.outer_depth);
    m.pinch = l(pinch, o.pinch);
    m.pinch_width = l(pinch_width, o.pinch_width);
    m.sideways = l(sideways, o.sideways);
    m.dispersion = l(dispersion, o.dispersion);
    m.corner_dispersion = l(corner_dispersion, o.corner_dispersion);
    m.blur = l(blur, o.blur);
    m.magnify = l(magnify, o.magnify);
    m.light_range = l2(light_range, o.light_range);
    m.dark_range = l2(dark_range, o.dark_range);
    m.saturation = l(saturation, o.saturation);
    m.rim = l(rim, o.rim);
    m.rim_width = l(rim_width, o.rim_width);
    m.rim_base = l(rim_base, o.rim_base);
    m.dark_edge = l(dark_edge, o.dark_edge);
    m.light_spill = l(light_spill, o.light_spill);
    m.inner_glow = l(inner_glow, o.inner_glow);
    m.inner_shadow = l(inner_shadow, o.inner_shadow);
    m.shadow = l(shadow, o.shadow);
    m.shadow_radius = l(shadow_radius, o.shadow_radius);
    m.shadow_y = l(shadow_y, o.shadow_y);
    m.shadow_tint = l(shadow_tint, o.shadow_tint);
    if (tint && o.tint) {
        m.tint = tint->lerp(*o.tint, t);
    } else if (tint) {
        m.tint = tint->fade(1.0f - t);
    } else if (o.tint) {
        m.tint = o.tint->fade(t);
    }
    m.tint_follow = l(tint_follow, o.tint_follow);
    m.glass_tint_response = l(glass_tint_response, o.glass_tint_response);
    m.liquidity = l(liquidity, o.liquidity);
    return m;
}

bool Material::equal(const Material& o) const {
    return refraction == o.refraction && depth == o.depth && outer_refraction == o.outer_refraction
        && outer_depth == o.outer_depth && pinch == o.pinch && pinch_width == o.pinch_width
        && sideways == o.sideways && dispersion == o.dispersion
        && corner_dispersion == o.corner_dispersion && blur == o.blur && magnify == o.magnify
        && light_range == o.light_range && dark_range == o.dark_range && saturation == o.saturation
        && rim == o.rim && rim_width == o.rim_width && rim_base == o.rim_base
        && dark_edge == o.dark_edge && light_spill == o.light_spill && inner_glow == o.inner_glow
        && inner_shadow == o.inner_shadow && shadow == o.shadow && shadow_radius == o.shadow_radius
        && shadow_y == o.shadow_y && shadow_tint == o.shadow_tint && tint == o.tint
        && tint_follow == o.tint_follow && glass_tint_response == o.glass_tint_response
        && liquidity == o.liquidity;
}

// --- Glass -----------------------------------------------------------------

Glass Glass::make(const Rect& rect, const Corner& corner, const Material& material) {
    return group({GlassShape::make(rect, corner)}, material);
}

Glass Glass::group(std::vector<GlassShape> shapes, const Material& material) {
    Glass g;
    g.shapes = std::move(shapes);
    g.material = material;
    return g;
}

Glass Glass::with_presence(float p) const {
    Glass g = *this;
    g.presence = clamp(p, 0.0f, 1.0f);
    return g;
}

Glass Glass::with_glow(const Vec2& position, float strength) const {
    Glass g = *this;
    g.glow = strength > 0.001f ? std::make_optional(std::make_pair(position, strength < 1.0f ? strength : 1.0f))
                               : std::nullopt;
    return g;
}

Glass Glass::with_fuse(float distance) const {
    Glass g = *this;
    g.fuse = distance;
    return g;
}

Glass Glass::with_darkness(float d) const {
    Glass g = *this;
    g.darkness = clamp(d, 0.0f, 1.0f);
    return g;
}

Rect Glass::bounds() const {
    Rect out = Rect::NOTHING();
    for (const auto& s : shapes) {
        out = out.union_with(s.rect);
    }
    return out;
}

}  // namespace fluido
