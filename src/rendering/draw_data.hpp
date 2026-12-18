// Private draw data of the paint layer: the GPU instance layouts the WGSL
// shaders read, the per-layer lists and the flattened frame. Kept out of the
// public headers.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include <fluido/color.hpp>
#include <fluido/paint.hpp>
#include <fluido/geometry.hpp>
#include <fluido/material.hpp>

namespace fluido {

// Shape kinds, matching the WGSL constants.
constexpr std::uint32_t SHAPE_RRECT = 0;
constexpr std::uint32_t SHAPE_GLYPH = 1;
constexpr std::uint32_t SHAPE_SPRITE = 2;
constexpr std::uint32_t SHAPE_IMAGE = 3;
constexpr std::uint32_t SHAPE_ARC = 4;
constexpr std::uint32_t SHAPE_LINE = 5;

/// One drawn shape, as the shape shader reads it. 112 bytes.
struct ShapeInst {
    std::array<float, 4> rect;
    std::array<float, 4> uv;
    std::array<float, 4> color;
    std::array<float, 4> color2;
    std::array<float, 2> radius;
    float stroke;
    float soft;
    std::array<float, 4> clip;
    std::uint32_t kind;
    std::uint32_t mask;
    float power;
    float pad;
};
static_assert(sizeof(ShapeInst) == 112, "the WGSL Shape struct is 112 bytes");
static_assert(offsetof(ShapeInst, rect) == 0);
static_assert(offsetof(ShapeInst, uv) == 16);
static_assert(offsetof(ShapeInst, color) == 32);
static_assert(offsetof(ShapeInst, color2) == 48);
static_assert(offsetof(ShapeInst, radius) == 64);
static_assert(offsetof(ShapeInst, stroke) == 72);
static_assert(offsetof(ShapeInst, soft) == 76);
static_assert(offsetof(ShapeInst, clip) == 80);
static_assert(offsetof(ShapeInst, kind) == 96);
static_assert(offsetof(ShapeInst, mask) == 100);
static_assert(offsetof(ShapeInst, power) == 104);
static_assert(offsetof(ShapeInst, pad) == 108);

/// One mask, as the common shader reads it. 64 bytes.
struct MaskInst {
    std::array<float, 4> rect;
    std::array<float, 2> radius;
    float power;
    float invert;
    std::array<float, 4> feather;
    /// Number of the mask this one is combined with. 0 is none.
    std::uint32_t parent;
    std::array<std::uint32_t, 3> pad;
};
static_assert(sizeof(MaskInst) == 64, "the WGSL Mask struct is 64 bytes");
static_assert(offsetof(MaskInst, rect) == 0);
static_assert(offsetof(MaskInst, radius) == 16);
static_assert(offsetof(MaskInst, power) == 24);
static_assert(offsetof(MaskInst, invert) == 28);
static_assert(offsetof(MaskInst, feather) == 32);
static_assert(offsetof(MaskInst, parent) == 48);

/// One glass shape, as the glass shader reads it. 48 bytes.
struct GShapeInst {
    std::array<float, 2> center;
    std::array<float, 2> half;
    std::array<float, 2> radius;
    float power;
    float pad;
    std::array<float, 4> tint;
};
static_assert(sizeof(GShapeInst) == 48, "the WGSL GShape struct is 48 bytes");
static_assert(offsetof(GShapeInst, center) == 0);
static_assert(offsetof(GShapeInst, half) == 8);
static_assert(offsetof(GShapeInst, radius) == 16);
static_assert(offsetof(GShapeInst, power) == 24);
static_assert(offsetof(GShapeInst, tint) == 32);

/// One glass element, as the glass shader reads it. 208 bytes.
struct GlassInst {
    std::array<float, 4> bounds;
    std::array<float, 4> clip;
    /// x: sideways, y: corner dispersion, z: darkness, w: tint follow.
    std::array<float, 4> tint;
    std::uint32_t shape_start;
    std::uint32_t shape_count;
    std::uint32_t mask;
    float fuse;
    float inner_amount;
    float inner_height;
    float outer_amount;
    float outer_height;
    float dispersion;
    float blur;
    float magnify;
    float opacity;
    float face_lo;
    float face_hi;
    float saturation;
    float light_bend;
    float rim;
    float rim_width;
    float dark_edge;
    float light_spill;
    float inner_glow;
    float inner_shadow;
    float brightness;
    float rim_base;
    float pinch;
    float pinch_width;
    std::array<float, 2> origin;
    float shadow;
    float shadow_radius;
    float shadow_y;
    float shadow_tint;
    std::array<float, 2> glow_pos;
    float glow;
    float glow_radius;
    /// The inside of the body drawn at half resolution, in pixels. Set by
    /// the renderer; empty when the glass is drawn at full resolution.
    std::array<float, 4> interior;
};
static_assert(sizeof(GlassInst) == 208, "the WGSL Glass struct is 208 bytes");
static_assert(offsetof(GlassInst, bounds) == 0);
static_assert(offsetof(GlassInst, clip) == 16);
static_assert(offsetof(GlassInst, tint) == 32);
static_assert(offsetof(GlassInst, shape_start) == 48);
static_assert(offsetof(GlassInst, fuse) == 60);
static_assert(offsetof(GlassInst, inner_amount) == 64);
static_assert(offsetof(GlassInst, dispersion) == 80);
static_assert(offsetof(GlassInst, face_lo) == 96);
static_assert(offsetof(GlassInst, rim) == 112);
static_assert(offsetof(GlassInst, inner_glow) == 128);
static_assert(offsetof(GlassInst, rim_base) == 140);
static_assert(offsetof(GlassInst, pinch) == 144);
static_assert(offsetof(GlassInst, origin) == 152);
static_assert(offsetof(GlassInst, shadow) == 160);
static_assert(offsetof(GlassInst, glow_pos) == 176);
static_assert(offsetof(GlassInst, interior) == 192);

/// Draw command: a run of shapes with one image bound, or a glass element.
struct Cmd {
    struct Shapes {
        std::uint32_t start;
        std::uint32_t end;
        ImageId image;
    };
    struct GlassCmd {
        std::uint32_t index;
        std::uint32_t probe;
    };
    std::variant<Shapes, GlassCmd> data;
};

/// One layer of a frame in construction.
struct LayerList {
    std::vector<ShapeInst> shapes;
    std::vector<std::pair<GlassInst, std::optional<std::uint64_t>>> glasses;
    /// (is_glass, index, image)
    std::vector<std::tuple<bool, std::uint32_t, ImageId>> order;
};

/// Flattened frame, consumed by the renderer.
struct DrawData {
    std::vector<ShapeInst> shapes;
    std::vector<GlassInst> glasses;
    std::vector<GShapeInst> gshapes;
    std::vector<MaskInst> masks;
    std::vector<Cmd> cmds;
    /// Keys of measured elements, in probe order.
    std::vector<std::pair<std::uint64_t, std::array<float, 4>>> probes;
    std::array<float, 4> clear{};
    std::array<float, 2> light{};
    float time = 0.0f;
    float ppp = 1.0f;
    /// 0 full, 1 reduced, 2 low, or `QUALITY_AUTO` when the renderer
    /// adapts the step on its own.
    std::uint8_t quality = 0;
};

/// The renderer picks the quality step itself.
inline constexpr std::uint8_t QUALITY_AUTO = 255;

/// Global material adjustments, from the theme.
struct Paint {
    float ppp = 1.0f;
    std::vector<LayerList> layers;
    DrawData data;
    float glass_tint = 0.0f;
    bool reduce_transparency = false;
    bool increase_contrast = false;

    void begin(float pixels_per_point);
    void ensure_layer(std::size_t i);
    /// Concatenate layers in the given order.
    void flatten(const std::vector<std::size_t>& order);
};

/// Marks a shape that does not care which image is bound.
inline constexpr ImageId ANY_IMAGE{0xFFFFFFFFu};

}  // namespace fluido
