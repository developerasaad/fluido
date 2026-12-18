// The glass material: corner shapes, material parameters and presets, and
// glass elements ready to paint.

#pragma once

#include <optional>
#include <utility>
#include <vector>

#include <fluido/color.hpp>
#include <fluido/geometry.hpp>

namespace fluido {

/// The shape of a rectangle's corners.
///
/// Rounded corners are continuous: the curvature ramps up instead of jumping
/// where the straight edge ends, as on Apple platforms. A plain number
/// converts to `Corner::Radius`.
struct Corner {
    enum class Kind {
        /// Continuous corners that look like a circular corner of a radius.
        Radius,
        /// Fully rounded ends, slightly squared off the way iOS draws them.
        Capsule,
        /// A capsule of size `base` stretched to the size of the rectangle,
        /// each axis on its own. `power` above 2 squares the shoulders off.
        Stretched,
        /// Circular corners of a radius, without the continuous curve.
        Circular,
    };

    Kind kind = Kind::Radius;
    /// Radius for `Radius`/`Circular`.
    float radius = 0.0f;
    /// Capsule size for `Stretched`.
    Vec2 base;
    /// Exponent of the corner curve for `Stretched`. 2 is a circle.
    float power = 2.0f;

    /// Continuous corners that look like a circular corner of `r`.
    static Corner radius_of(float r) { return Corner(Kind::Radius, r, {}, 2.0f); }
    /// Fully rounded ends, slightly squared off the way iOS draws them.
    static Corner capsule() { return Corner(Kind::Capsule, 0.0f, {}, 2.0f); }
    /// A capsule of size `base` stretched to the size of the rectangle.
    static Corner stretched(const Vec2& base, float power) {
        return Corner(Kind::Stretched, 0.0f, base, power);
    }
    /// Circular corners of `r`, without the continuous curve.
    static Corner circular(float r) { return Corner(Kind::Circular, r, {}, 2.0f); }

    Corner() = default;

    /// A radius converts to continuous corners, like `impl Into<Corner>` for
    /// `f32` upstream.
    Corner(float r) : kind(Kind::Radius), radius(r) {}

    /// Returns the corner radii and the exponent of the corner curve for a
    /// rectangle of `size`.
    std::pair<Vec2, float> resolve(const Vec2& size) const;

    friend bool operator==(const Corner& a, const Corner& b) {
        return a.kind == b.kind && a.radius == b.radius && a.base == b.base && a.power == b.power;
    }

  private:
    constexpr Corner(Kind k, float r, const Vec2& b, float p)
        : kind(k), radius(r), base(b), power(p) {}
};

/// The optical parameters of glass. Lengths are in points.
///
/// The surface is flat in the middle and curves down near its outline. Light
/// passing through the curved part bends towards the middle, so the edge
/// shows the backdrop from further inside. Start from a preset such as
/// `Material::REGULAR` and change what you need.
struct Material {
    /// How far the curved edge bends the backdrop towards the middle.
    float refraction = 0.0f;
    /// Width of the curved edge, measured inwards from the outline.
    float depth = 0.0f;
    /// Bend in the opposite direction, in a thin ring right at the outline.
    float outer_refraction = 0.0f;
    /// Width of the outer ring.
    float outer_depth = 0.0f;
    /// Outward bend in a wide zone further in, like the raised shoulder of a
    /// drop of liquid.
    float pinch = 0.0f;
    /// Width of the pinch zone.
    float pinch_width = 0.0f;
    /// 0 bends equally in all directions. At 1 the main bend works only
    /// sideways and the pinch only up and down.
    float sideways = 0.0f;
    /// Separation of colors at the edge, as a fraction of the bend.
    float dispersion = 0.0f;
    /// 0 separates colors evenly around the outline. At 1 only the corners
    /// do, with the order of the colors alternating from corner to corner.
    float corner_dispersion = 0.0f;
    /// Blur radius of the backdrop.
    float blur = 0.0f;
    /// Magnification of the backdrop. 1 shows it at its real size.
    float magnify = 1.0f;
    /// Range the backdrop brightness is mapped to on light glass, as
    /// `(darkest, brightest)`.
    std::pair<float, float> light_range = {0.0f, 1.0f};
    /// Range the backdrop brightness is mapped to on dark glass.
    std::pair<float, float> dark_range = {0.0f, 1.0f};
    /// Color saturation of the backdrop. 1 keeps it unchanged.
    float saturation = 1.0f;
    /// Strength of the bright edge that catches the light.
    float rim = 0.0f;
    /// Width of the bright edge.
    float rim_width = 0.0f;
    /// Part of the bright edge that shows all around, whatever the light
    /// direction.
    float rim_base = 0.0f;
    /// Strength of the thin dark line just inside the outline.
    float dark_edge = 0.0f;
    /// Light from the surroundings that spills onto the edge.
    float light_spill = 0.0f;
    /// Glow on the side facing away from the light.
    float inner_glow = 0.0f;
    /// Shade on the side facing the light.
    float inner_shadow = 0.0f;
    /// Opacity of the drop shadow.
    float shadow = 0.0f;
    /// Blur radius of the drop shadow.
    float shadow_radius = 0.0f;
    /// Downward offset of the drop shadow.
    float shadow_y = 0.0f;
    /// How much of the color of the light passing through the shadow carries,
    /// from 0 (gray) to 1.
    float shadow_tint = 0.0f;
    /// Colored glass. The alpha is the strength of the color.
    std::optional<Color> tint;
    /// How much the tint follows the brightness of the backdrop. 0 is a flat
    /// fill.
    float tint_follow = 1.0f;
    /// How much `Theme::glass_tint` and reduced transparency change this
    /// material, from 0 to 1. Use 0 for glass that must stay clear, such as
    /// a lens above its own label.
    float glass_tint_response = 1.0f;
    /// How liquid the glass feels in motion, from 0 (rigid) to 1. Liquid
    /// glass stretches more as it speeds up and slows down, and wobbles
    /// longer before it settles. 0.5 is the default of every preset.
    float liquidity = 0.5f;

    /// Controls and bars. Readable over any content.
    static const Material REGULAR;
    /// Clear glass that stays transparent, for controls over photos and video.
    static const Material CLEAR;
    /// Menus, sheets, windows and panels: thicker, with a deeper shadow and
    /// softer light.
    static const Material THICK;
    /// The lens a slider, switch or segment thumb turns into while it is held.
    static const Material LENS;
    /// The selection of a tab bar while it is held: a clear blob that stands
    /// out from the bar.
    static const Material BLOB;
    /// Bends the tab labels under `Material::BLOB`: near its outline they
    /// smear inwards.
    static const Material BLOB_LABELS;

    /// Glass that only blurs: no bend, edge, light, shadow or tint. See
    /// `Painter::blur`. (Called `Material::blur` upstream; renamed because
    /// the blur radius is a field of the same name.)
    static Material blur_only(float radius);

    /// Returns the material colored with `color`. Its alpha is the strength.
    Material tinted(Color color) const;

    /// Returns a material that looks the same on an element `k` times as
    /// large.
    Material scaled(float k) const;

    /// Mixes towards `other`: `t` = 0 gives `*this`, 1 gives `other`. Used
    /// when one kind of glass turns into another.
    Material lerp(const Material& other, float t) const;

    friend bool operator==(const Material& a, const Material& b) { return a.equal(b); }

  private:
    bool equal(const Material& o) const;
};

/// One shape of a glass element. Shapes of one element that come close fuse
/// like drops of liquid.
struct GlassShape {
    /// Where the shape is.
    Rect rect;
    /// Its corners.
    Corner corner;
    /// A color for this shape only, instead of the material tint.
    std::optional<Color> tint;

    /// Creates a shape.
    static GlassShape make(const Rect& rect, const Corner& corner) {
        return GlassShape{rect, corner, std::nullopt};
    }

    /// Colors this shape only.
    GlassShape tinted(std::optional<Color> color) const {
        return GlassShape{rect, corner, color};
    }
};

/// A glass element ready to paint with `Painter::glass`.
///
/// Call `Context::prepare_glass` before painting, so the element adapts to
/// what is behind it.
struct Glass {
    /// The shapes of the element. Usually one.
    std::vector<GlassShape> shapes;
    /// The material.
    Material material;
    /// Distance in points at which neighbouring shapes start to merge.
    float fuse = 12.0f;
    /// How formed the element is, from 0 (absent) to 1. It scales the optics,
    /// not just the opacity, so glass appears by thickening.
    float presence = 1.0f;
    /// 0 uses the light range of the material, 1 the dark range.
    float darkness = 0.0f;
    /// Extra shadow over busy content.
    float shadow_boost = 0.0f;
    /// Even brightening, used as press feedback.
    float brightness = 0.0f;
    /// Extra rotation of the highlights, in radians.
    float light_bend = 0.0f;
    /// Light under a finger or pointer that presses the glass: where it
    /// touches, in points, and how strong the light is, from 0 to 1.
    std::optional<std::pair<Vec2, float>> glow;

    /// (Internal) key the backdrop is measured under.
    std::optional<std::uint64_t> stat_key;

    /// Creates an element of one shape.
    static Glass make(const Rect& rect, const Corner& corner, const Material& material);
    /// Creates an element of several shapes that fuse where they come close.
    static Glass group(std::vector<GlassShape> shapes, const Material& material);

    /// Sets `presence`.
    Glass with_presence(float p) const;
    /// Sets the press glow: light at `position` with `strength` from 0 to 1.
    Glass with_glow(const Vec2& position, float strength) const;
    /// Sets `fuse`.
    Glass with_fuse(float distance) const;
    /// Sets `darkness`.
    Glass with_darkness(float d) const;

    /// Returns the rectangle around all shapes.
    Rect bounds() const;
};

}  // namespace fluido
