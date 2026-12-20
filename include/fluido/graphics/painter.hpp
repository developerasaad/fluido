// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <memory>

#include <fluido/foundation/color.hpp>
#include <fluido/foundation/error.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/transform.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

#include <fluido/graphics/image.hpp>
#include <fluido/graphics/material.hpp>
#include <fluido/graphics/path.hpp>
#include <fluido/graphics/render_frame.hpp>
#include <fluido/graphics/shape.hpp>
#include <fluido/text/text_layout.hpp>

namespace fluido {

class DisplayList;

// Pure CPU recording of one frame's drawing operations. A Painter records
// ordered commands into a display list; it never submits GPU work, touches
// native state or observes live UI. Scopes (clip, transform, opacity and
// isolated groups) are pushed by the methods returning a Scope token; the
// token's destruction pops the scope, and finish() requires every pushed
// scope to have been popped.
//
// Clip scopes are rectangle clips in the current local space. A clip is
// enforced exactly when the accumulated transform at push time is
// axis-aligned (translation and positive scaling); a clip pushed under a
// rotating or shearing transform fails with Unsupported at record time
// instead of degrading into a loose bounding box.
//
// Transform scopes compose the given transform onto the accumulated one;
// the recorded drawing positions are mapped through it at render time.
//
// Opacity scopes multiply the alpha of every later draw in scope by alpha
// (non-isolated: overlapping draws blend before the factor applies). For
// group opacity with isolation of overlapping content use group(), which
// composites everything recorded in scope as one offscreen layer.
//
// Scope tokens must not outlive the Painter that issued them.
class Painter {
public:
    FLUIDO_API Painter();
    FLUIDO_API ~Painter();
    FLUIDO_API Painter(Painter&&) noexcept;
    FLUIDO_API Painter& operator=(Painter&&) noexcept;
    Painter(const Painter&) = delete;
    Painter& operator=(const Painter&) = delete;

    // Solid fills. fill_rect/fill_rounded_rect/fill_ellipse draw the
    // analytic shape with the color; fill_path rasterizes the recorded path
    // with its fill rule. Colors are already linear premultiplied values;
    // construct them with the Color factory naming the source encoding.
    FLUIDO_API void fill_rect(const Rect& rect, const Color& color);
    FLUIDO_API void fill_rounded_rect(const Rect& rect, float corner_radius,
                                      const Color& color);
    FLUIDO_API void fill_ellipse(const Rect& bounds, const Color& color);
    FLUIDO_API void fill_path(const Path& path, const Color& color);
    FLUIDO_API void stroke_path(const Path& path, const StrokeStyle& style,
                                const Color& color);

    // Material draw of a shape. With the solid material of this phase it is
    // the material-form entry point of the same shape coverage the plain
    // fills use; later material alternatives reuse it unchanged.
    FLUIDO_API void draw_material(const Shape& shape, const Material& material);

    // Image draw: the image's full content scaled into destination (in the
    // current local space). The image handle must be alive at render time;
    // stale handles fail the render.
    FLUIDO_API void draw_image(const Image& image, const Rect& destination);

    // Text draw: the immutable layout's glyphs filled with the color at the
    // position (local space). The layout must come from the TextSystem the
    // frame's text lease names; a different origin fails the render. The
    // frame's FinishFrameInfo must carry that lease for text draws.
    FLUIDO_API void draw_text(const TextLayout& layout,
                              const Point& position, const Color& color);

    // Scoped state. clip() and the drawing methods validate their inputs;
    // recording failures mark the painter failed and finish() reports them.
    class Scope;
    // Explicit material group scope (DESIGN.txt 7.5): the frost/glass
    // shapes recorded inside merge smoothly within `merge_distance`
    // logical units through a bounded SDF union. The group's members must
    // be Shape draws with material descriptions; a plain solid draw inside
    // the scope is a normal draw, not a member. The id identifies the
    // logical cluster; nesting material groups is not supported.
    [[nodiscard]] FLUIDO_API Scope material_group(MaterialGroupId id,
                                                  float merge_distance);

    [[nodiscard]] FLUIDO_API Scope clip(const Rect& rect);
    [[nodiscard]] FLUIDO_API Scope transform(const Transform& transform);
    [[nodiscard]] FLUIDO_API Scope opacity(float alpha);
    [[nodiscard]] FLUIDO_API Scope group(float group_opacity);

    // Finishes the recording and produces the immutable frame payload.
    // Fails when scopes remain open, inputs were invalid, or the frame info
    // does not validate (nonzero surface, valid extents, finite transform
    // accumulation).
    [[nodiscard]] FLUIDO_API Result<RenderFrame> finish(
        const RenderFrameInfo& info);

private:
    friend class Scope;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Move-only token that pops exactly one pushed scope on destruction.
class Painter::Scope {
public:
    FLUIDO_API Scope() = default;
    FLUIDO_API Scope(Scope&& other) noexcept;
    FLUIDO_API Scope& operator=(Scope&&) noexcept;
    FLUIDO_API ~Scope();

private:
    friend class Painter;
    explicit Scope(Painter* painter) noexcept : painter_(painter) {}

    Painter* painter_ = nullptr;
};

} // namespace fluido
