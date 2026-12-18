#include "rendering/draw_data.hpp"

#include <fluido/paint.hpp>
#include <fluido/theme.hpp>

#include <algorithm>
#include <cmath>

namespace fluido {

// --- Paint -------------------------------------------------------------------

void Paint::begin(float pixels_per_point) {
    ppp = pixels_per_point;
    for (LayerList& l : layers) {
        l.shapes.clear();
        l.glasses.clear();
        l.order.clear();
    }
    data.shapes.clear();
    data.glasses.clear();
    data.gshapes.clear();
    data.masks.clear();
    data.cmds.clear();
    data.probes.clear();
}

void Paint::ensure_layer(std::size_t i) {
    while (layers.size() <= i) {
        layers.emplace_back();
    }
}

void Paint::flatten(const std::vector<std::size_t>& order) {
    DrawData& d = data;
    for (const std::size_t li : order) {
        const LayerList& l = layers[li];
        for (const auto& [is_glass, idx, image] : l.order) {
            if (is_glass) {
                const auto& [g, key] = l.glasses[idx];
                const std::uint32_t index = static_cast<std::uint32_t>(d.glasses.size());
                d.glasses.push_back(g);
                std::uint32_t probe = 0xFFFFFFFFu;
                if (key) {
                    const GShapeInst& s = d.gshapes[g.shape_start];
                    d.probes.emplace_back(
                        *key,
                        std::array<float, 4>{
                            s.center[0] - s.half[0],
                            s.center[1] - s.half[1],
                            s.center[0] + s.half[0],
                            s.center[1] + s.half[1],
                        });
                    probe = static_cast<std::uint32_t>(d.probes.size() - 1);
                }
                d.cmds.push_back(Cmd{Cmd::GlassCmd{index, probe}});
            } else {
                const std::uint32_t at = static_cast<std::uint32_t>(d.shapes.size());
                d.shapes.push_back(l.shapes[idx]);
                const bool can_merge = !d.cmds.empty()
                    && std::holds_alternative<Cmd::Shapes>(d.cmds.back().data);
                if (can_merge) {
                    Cmd::Shapes& last = std::get<Cmd::Shapes>(d.cmds.back().data);
                    const bool same_image =
                        last.image == image || image.value == 0xFFFFFFFFu
                        || last.image.value == 0xFFFFFFFFu;
                    if (last.end == at && same_image) {
                        last.end += 1;
                        if (last.image.value == 0xFFFFFFFFu) {
                            last.image = image;
                        }
                        continue;
                    }
                }
                d.cmds.push_back(Cmd{Cmd::Shapes{at, at + 1, image}});
            }
        }
    }
    for (Cmd& c : d.cmds) {
        if (auto* shapes = std::get_if<Cmd::Shapes>(&c.data);
            shapes && shapes->image.value == 0xFFFFFFFFu) {
            shapes->image = ImageId(0);
        }
    }
}

// --- Painter -----------------------------------------------------------------

Painter::Painter(
    Paint& paint,
    TextEngine& text,
    std::size_t layer_,
    const Rect& clip_,
    bool hidden)
    : layer(layer_), clip(clip_), paint_(&paint), text_(&text), hidden_(hidden) {}

std::array<float, 4> Painter::to_px(const Rect& r) const {
    const float s = paint_->ppp;
    return {r.min.x * s, r.min.y * s, r.max.x * s, r.max.y * s};
}

void Painter::push_shape(ShapeInst s, ImageId image) {
    if (hidden_ || (s.color[3] <= 0.0f && s.color2[3] <= 0.0f)) {
        return;
    }
    const float e = s.kind == SHAPE_RRECT ? s.soft * 2.5f + s.stroke : s.stroke;
    const auto& c = s.clip;
    const float x0 = std::min(s.rect[0], s.rect[2]) - e;
    const float x1 = std::max(s.rect[0], s.rect[2]) + e;
    const float y0 = std::min(s.rect[1], s.rect[3]) - e;
    const float y1 = std::max(s.rect[1], s.rect[3]) + e;
    if (x1 < c[0] || y1 < c[1] || x0 > c[2] || y0 > c[3]) {
        return;
    }
    LayerList& l = paint_->layers[layer];
    l.order.emplace_back(false, static_cast<std::uint32_t>(l.shapes.size()), image);
    l.shapes.push_back(s);
}

ShapeInst Painter::base_shape(const Rect& r, Color color) {
    ShapeInst s{};
    s.rect = to_px(r);
    s.color = color.fade(opacity).to_array();
    s.color2 = color.fade(opacity).to_array();
    s.clip = to_px(clip);
    s.kind = SHAPE_RRECT;
    s.mask = mask;
    s.power = 2.0f;
    return s;
}

void Painter::round_shape(ShapeInst& s, const Rect& r, const Corner& corner) {
    const auto [rad, n] = corner.resolve(r.size());
    s.radius = {rad.x * paint_->ppp, rad.y * paint_->ppp};
    s.power = n;
}

std::uint32_t Painter::add_mask(
    const Rect& rect,
    const Corner& corner,
    bool invert,
    const Feather& feather) {
    const auto [rad, n] = corner.resolve(rect.size());
    const float s = paint_->ppp;
    MaskInst m{};
    m.rect = to_px(rect);
    m.radius = {rad.x * s, rad.y * s};
    m.power = n;
    m.invert = invert ? 1.0f : 0.0f;
    m.feather = {feather.left * s, feather.top * s, feather.right * s, feather.bottom * s};
    m.parent = mask;
    paint_->data.masks.push_back(m);
    return static_cast<std::uint32_t>(paint_->data.masks.size());
}

void Painter::fill(const Rect& rect, const Corner& corner, Color color) {
    ShapeInst s = base_shape(rect, color);
    round_shape(s, rect, corner);
    push_shape(s, ANY_IMAGE);
}

void Painter::gradient(
    const Rect& rect,
    const Corner& corner,
    Color start,
    Color end,
    const Vec2& direction) {
    ShapeInst s = base_shape(rect, start);
    round_shape(s, rect, corner);
    s.color2 = end.fade(opacity).to_array();
    s.uv = {direction.x, direction.y, 0.0f, 0.0f};
    push_shape(s, ANY_IMAGE);
}

void Painter::stroke(const Rect& rect, const Corner& corner, float width, Color color) {
    ShapeInst s = base_shape(rect, color);
    round_shape(s, rect, corner);
    s.stroke = std::max(width * paint_->ppp, 0.75f);
    push_shape(s, ANY_IMAGE);
}

void Painter::shadow(const Rect& rect, const Corner& corner, float softness, Color color) {
    ShapeInst s = base_shape(rect, color);
    round_shape(s, rect, corner);
    s.soft = softness * paint_->ppp;
    push_shape(s, ANY_IMAGE);
}

void Painter::line(const Vec2& from, const Vec2& to, float width, Color color) {
    ShapeInst s = base_shape(Rect{from, to}, color);
    s.stroke = std::max(width * 0.5f * paint_->ppp, 0.35f);
    s.kind = SHAPE_LINE;
    push_shape(s, ANY_IMAGE);
}

void Painter::arc(
    const Vec2& center,
    float radius,
    float width,
    float start,
    float sweep,
    Color start_color,
    Color end_color) {
    ShapeInst s =
        base_shape(Rect::from_center_size(center, Vec2::splat(radius * 2.0f)), start_color);
    s.color2 = end_color.fade(opacity).to_array();
    constexpr float TAU = 6.28318530717958647692f;
    const float clamped = sweep < 0.0f ? 0.0f : (sweep > TAU ? TAU : sweep);
    s.radius = {start, clamped};
    s.stroke = width * 0.5f * paint_->ppp;
    s.kind = SHAPE_ARC;
    push_shape(s, ANY_IMAGE);
}

void Painter::image(
    const Rect& rect,
    const Corner& corner,
    ImageId image,
    const Rect& uv,
    Color tint) {
    ShapeInst s = base_shape(rect, tint);
    round_shape(s, rect, corner);
    s.uv = {uv.min.x, uv.min.y, uv.max.x, uv.max.y};
    s.kind = SHAPE_IMAGE;
    push_shape(s, image);
}

void Painter::text(
    const Vec2& position,
    const std::shared_ptr<const TextLayout>& layout,
    Color color) {
    text_scaled(position, layout, color, 1.0f, position);
}

void Painter::text_scaled(
    const Vec2& position,
    const std::shared_ptr<const TextLayout>& layout,
    Color color,
    float scale,
    const Vec2& origin) {
    if (hidden_ || color.a * opacity <= 0.002f) {
        return;
    }
#ifndef FLUIDO_WITH_TEXT
    // The text stack is not part of this build.
    (void)position;
    (void)layout;
    (void)scale;
    (void)origin;
    return;
#else
    const float ppp = paint_->ppp;
    const bool moving = std::abs(scale - 1.0f) > 1e-3f;
    const float want = layout->font_size * ppp * scale;
    const float px = moving ? std::max(std::round(want * 2.0f), 2.0f) * 0.5f
                            : layout->font_size * ppp;
    const float residual = moving ? want / px : 1.0f;
    const Vec2 about_px = origin * ppp;
    // Text wholly outside the clip is not rasterized at all, and glyphs
    // outside it are skipped before they reach the atlas.
    const float margin = layout->font_size * std::max(scale, 1.0f) * 1.5f;
    const Vec2 a = origin + (position - origin) * scale;
    const Vec2 b = origin + (position + layout->size - origin) * scale;
    const Rect bounds = Rect{a.min(b), a.max(b)};
    if (!bounds.expand(margin).intersects(clip)) {
        return;
    }
    const Rect near = clip.expand(margin);
    for (const Glyph& g : layout->glyphs()) {
        const Vec2 at_pt = origin + (position + g.pos - origin) * scale;
        if (!near.contains(at_pt)) {
            continue;
        }
        // Baselines sit on whole pixels at rest. While scaled, the glyph
        // moves away from that same snapped place, so the text lands
        // exactly where it rests and never hops by a fraction of a pixel
        // when the scale reaches 1.
        Vec2 rest = (position + g.pos) * ppp;
        rest.y = std::round(rest.y);
        const Vec2 at = moving ? about_px + (rest - about_px) * scale : rest;
        const auto placed = text_->glyph(g, px, at);
        if (!placed) continue;
        const auto& [entry, offset] = *placed;
        const Vec2 min = moving ? at + (offset - at + entry.offset) * residual : offset + entry.offset;
        const Vec2 max = min + entry.size * residual;
        ShapeInst s = base_shape(Rect{}, color);
        s.rect = {min.x, min.y, max.x, max.y};
        s.uv = {entry.uv[0], entry.uv[1], entry.uv[2], entry.uv[3]};
        s.kind = entry.color ? SHAPE_SPRITE : SHAPE_GLYPH;
        push_shape(s, ANY_IMAGE);
    }
#endif
}


void Painter::text_centered(
    const Rect& rect,
    const std::shared_ptr<const TextLayout>& layout,
    Color color,
    float scale) {
    const Vec2 pos = rect.center() - layout->size * 0.5f;
    text_scaled(pos, layout, color, scale, rect.center());
}

void Painter::icon(const Vec2& center, float size, Icon icon, Color color) {
    if (hidden_ || !Rect::from_center_size(center, Vec2::splat(size)).intersects(clip)) {
        return;
    }
#ifndef FLUIDO_WITH_TEXT
    (void)icon;
    (void)color;
    return;
#else
    const float want = size * paint_->ppp;
    // Even pixel sizes; small residual scale while animating.
    const float px = std::max(std::round(want / 2.0f) * 2.0f, 4.0f);
    const auto entry = text_->icon(icon, static_cast<std::uint32_t>(px));
    if (!entry) return;
    const Vec2 at = center * paint_->ppp;
    Vec2 min = at - Vec2::splat(want * 0.5f);
    if (std::abs(want - px) < 0.51f) {
        min = vec2(std::round(min.x), std::round(min.y));
    }
    ShapeInst s = base_shape(Rect{}, color);
    s.rect = {min.x, min.y, min.x + want, min.y + want};
    s.uv = {entry->uv[0], entry->uv[1], entry->uv[2], entry->uv[3]};
    s.kind = SHAPE_GLYPH;
    push_shape(s, ANY_IMAGE);
#endif
}

void Painter::blur(const Rect& rect, const Corner& corner, float radius) {
    if (radius < 0.5f) {
        return;
    }
    const float saved = opacity;
    opacity = 1.0f;
    glass(Glass::make(rect, corner, Material::blur_only(radius)));
    opacity = saved;
}

void Painter::glass(const Glass& g) {
    if (hidden_ || g.presence <= 0.001f || g.shapes.empty() || opacity <= 0.001f) {
        return;
    }
    const float s = paint_->ppp;
    const Material& m = g.material;
    // The setting runs from clear over the preset to fully tinted.
    const float setting = [](float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }(
        paint_->glass_tint);
    const float preset = Theme::DEFAULT_GLASS_TINT();
    const float frost = std::max((setting - preset) / (1.0f - preset), 0.0f) * m.glass_tint_response;
    const float clear = std::max((preset - setting) / preset, 0.0f) * m.glass_tint_response;
    const float solid_ui = paint_->reduce_transparency ? m.glass_tint_response : 0.0f;
    const float presence = g.presence * opacity;
    const std::uint32_t start = static_cast<std::uint32_t>(paint_->data.gshapes.size());
    float min_half = std::numeric_limits<float>::max();
    for (const GlassShape& sh : g.shapes) {
        const Vec2 size = sh.rect.size().max(Vec2::splat(0.5f));
        const auto [rad, n] = sh.corner.resolve(size);
        const Vec2 c = sh.rect.center();
        min_half = std::min(min_half, std::min(size.x, size.y) * 0.5f);
        Color tint_color = sh.tint ? *sh.tint : (m.tint ? *m.tint : Color::TRANSPARENT());
        // Do not let a missing tint drag neighbours towards black.
        if (tint_color.a <= 0.0f) {
            tint_color = (m.tint ? *m.tint : Color::WHITE()).alpha(0.0f);
        }
        GShapeInst inst{};
        inst.center = {c.x * s, c.y * s};
        inst.half = {size.x * 0.5f * s, size.y * 0.5f * s};
        inst.radius = {rad.x * s, rad.y * s};
        inst.power = n;
        inst.tint = tint_color.to_array();
        paint_->data.gshapes.push_back(inst);
    }
    // The curved part cannot be wider than the element, and the bend scales
    // with it so small controls keep the same look.
    const float max_depth = min_half * 0.98f;
    const float k = std::min(max_depth / std::max(m.depth, 0.1f), 1.0f);
    const float depth = m.depth * k;
    const float refraction = m.refraction * std::max(k, 0.35f) * presence;

    const float d = g.darkness;
    float lo = fluido::lerp(m.light_range.first, m.dark_range.first, d);
    float hi = fluido::lerp(m.light_range.second, m.dark_range.second, d);
    const float solid = std::max(solid_ui * 0.9f, frost * 0.72f);
    const float target = fluido::lerp(0.97f, 0.13f, d);
    if (!m.tint) {
        lo *= 1.0f - 0.05f * clear;
        hi = fluido::lerp(hi, 1.0f, 0.25f * clear);
    }
    // The frost setting moves from clear to fully tinted.
    if (!m.tint || m.tint_follow > 0.5f) {
        lo = fluido::lerp(lo, target, solid);
        hi = fluido::lerp(hi, fluido::lerp(1.0f, 0.18f, d), solid);
    }
    const float blur = m.blur * (1.0f + frost * 1.5f) * (1.0f - 0.62f * clear) + 12.0f * solid_ui;
    const Rect bounds = g.bounds();
    const float grow = m.shadow_radius * 2.0f + std::abs(m.shadow_y) + 3.0f;
    const float shadow = std::min(m.shadow * (1.0f + g.shadow_boost), 0.6f);
    // Stronger edges, except on glass that has no edge at all.
    const float hc = paint_->increase_contrast && m.rim > 0.0f ? 0.5f : 0.0f;
    const Vec2 c = bounds.center();
    // The light of a press covers small controls and stays a spot on large
    // ones.
    const auto [glow_at, glow_value] =
        g.glow ? *g.glow : std::make_pair(c, 0.0f);
    const float glow_radius = [](float v) {
        return v < 22.0f ? 22.0f : (v > 70.0f ? 70.0f : v);
    }(std::max(bounds.width(), bounds.height()) * 0.5f);

    GlassInst inst{};
    inst.bounds = to_px(bounds.expand(grow + g.fuse * 0.3f));
    inst.clip = to_px(clip);
    inst.tint = {m.sideways, m.corner_dispersion, d, m.tint_follow};
    inst.shape_start = start;
    inst.shape_count = static_cast<std::uint32_t>(g.shapes.size());
    inst.mask = mask;
    inst.fuse = g.fuse * s;
    inst.inner_amount = refraction * s;
    inst.inner_height = depth * s;
    inst.outer_amount = m.outer_refraction * k * presence * s;
    inst.outer_height = m.outer_depth * k * s;
    inst.dispersion = m.dispersion;
    inst.blur = blur * s * std::sqrt(presence);
    inst.magnify = fluido::lerp(1.0f, m.magnify, presence);
    inst.opacity = presence;
    inst.face_lo = lo;
    inst.face_hi = hi;
    inst.saturation = m.saturation;
    inst.light_bend = g.light_bend;
    inst.rim = std::min(m.rim * fluido::lerp(1.0f, 0.72f, d), 1.0f);
    inst.rim_width = m.rim_width * std::max(s, 1.0f);
    inst.dark_edge = std::min(m.dark_edge + hc, 0.9f);
    inst.light_spill = m.light_spill * presence;
    inst.inner_glow = m.inner_glow * fluido::lerp(1.0f, 0.6f, d);
    inst.inner_shadow = m.inner_shadow;
    inst.brightness = g.brightness;
    inst.rim_base = m.rim_base;
    inst.pinch = m.pinch * k * presence * s;
    inst.pinch_width = m.pinch_width * k * s;
    inst.origin = {c.x * s, c.y * s};
    inst.shadow = shadow * presence;
    inst.shadow_radius = m.shadow_radius * s;
    inst.shadow_y = m.shadow_y * s;
    inst.shadow_tint = m.shadow_tint;
    inst.glow_pos = {glow_at.x * s, glow_at.y * s};
    inst.glow = glow_value * presence;
    inst.glow_radius = glow_radius * s;
    inst.interior = {0.0f, 0.0f, 0.0f, 0.0f};

    LayerList& l = paint_->layers[layer];
    l.order.emplace_back(true, static_cast<std::uint32_t>(l.glasses.size()), ImageId(0));
    l.glasses.emplace_back(inst, g.stat_key);
}

}  // namespace fluido
