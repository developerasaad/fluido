// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <memory>

#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/foundation/time.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

class DisplayList;
class TextSystem;

// Inputs of an immutable graphics frame payload. The extents must agree
// with the render target the frame is rendered into: pixel_size is the
// checked conversion of logical_size at scale. In this phase the surface
// identity is any nonzero SurfaceId the caller uses to key renderer scene
// state; the Runtime surface registry becomes the issuing authority for it
// in the phase that implements runtime surfaces.
struct RenderFrameInfo {
    SurfaceId surface{};
    std::uint64_t scene_generation = 1;
    MonotonicTime timestamp{};
    Size logical_size{};
    PixelSize pixel_size{};
    Scale scale{};
    // Resource lease for text draws: the TextSystem whose layouts the
    // display list draws (the graphics/text seam). Null when the frame
    // records no text; a text draw with a null lease fails finish(). The
    // lease borrows the runtime's TextSystem for the render's glyph
    // rasterization; it must outlive the frame.
    TextSystem* text_system = nullptr;

    // full_damage = true (default) repaints the whole scene. false asks the
    // renderer's scene state to derive the damage by diffing the recorded
    // display list against the last successfully rendered one; the first
    // frame of a surface, a target extent change or an unprovable diff fall
    // back to a full repaint.
    bool full_damage = true;
};

// Immutable graphics-only frame payload consumed by Renderer::render. It
// contains the ordered display list recorded by a Painter, the frame
// identity and extents, and nothing from appearance, UI or runtime types.
// Ownership is move-only; a moved-from frame is invalid.
class RenderFrame {
public:
    FLUIDO_API RenderFrame();
    FLUIDO_API RenderFrame(RenderFrame&&) noexcept;
    FLUIDO_API RenderFrame& operator=(RenderFrame&&) noexcept;
    FLUIDO_API ~RenderFrame();

    bool is_valid() const noexcept { return impl_ != nullptr; }

    FLUIDO_API SurfaceId surface() const noexcept;
    FLUIDO_API std::uint64_t scene_generation() const noexcept;
    FLUIDO_API MonotonicTime timestamp() const noexcept;
    FLUIDO_API Size logical_size() const noexcept;
    FLUIDO_API PixelSize pixel_size() const noexcept;
    FLUIDO_API Scale scale() const noexcept;
    FLUIDO_API bool full_damage() const noexcept;
    // The frame's glyph-rasterization lease (null when no text is drawn).
    FLUIDO_API TextSystem* text_system() const noexcept;

    // Interior access for the renderer; the display list type itself stays
    // private to the graphics domain.
    FLUIDO_API const DisplayList& display_list() const noexcept;

private:
    friend class Painter;
    friend class Renderer;
    struct Impl;
    // Painter's finish() constructs the immutable payload from a balanced
    // recording and validated frame info.
    static RenderFrame recorded(DisplayList&& list,
                                const RenderFrameInfo& info);
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido
