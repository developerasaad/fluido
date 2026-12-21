// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <fluido/foundation/color.hpp>
#include <fluido/foundation/error.hpp>
#include <fluido/foundation/geometry.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

#include <fluido/graphics/image.hpp>
#include <fluido/graphics/render_frame.hpp>

namespace fluido {

namespace detail {

// Private backend seam of the graphics domain (the pinned Dawn
// implementation owns the definition): the opt-in embedding entry and the
// native presentation-target factory reach the renderer's device context
// through this class. Declared opaque here exactly like the runtime's
// HostServiceLink; no native type crosses the public surface.
class RendererBackendSeam;

} // namespace detail

// Storage encoding of an output render target. Rgba8SrgbEncoded holds
// sRGB-encoded bytes written by the renderer's single output conversion;
// Rgba16FloatLinear holds linear premultiplied half-float values with no
// transfer conversion (the headless/debug form for exact linear math).
// Bgra8SrgbEncoded is the native Wayland swapchain channel order: the same
// encoded byte policy as Rgba8SrgbEncoded with the red/blue channels
// swapped at the single output conversion (wl ARGB8888 buffers are BGRA in
// memory). Native presentation targets use it; it never appears in the
// headless capture pipeline.
enum class TargetFormat {
    Rgba8SrgbEncoded,
    Rgba16FloatLinear,
    Bgra8SrgbEncoded,
};

// Alpha convention of the target contents. Opaque targets receive the scene
// composited over RenderOptions::background with alpha forced to one;
// Premultiplied targets receive the scene as-is (linear premultiplied,
// encoded); Straight targets receive unassociated color with the transfer
// conversion applied once.
enum class TargetAlpha {
    Opaque,
    Premultiplied,
    Straight,
};

struct TargetMetadata {
    PixelSize extent{};
    TargetFormat format = TargetFormat::Rgba8SrgbEncoded;
    TargetAlpha alpha = TargetAlpha::Opaque;
    std::uint32_t device_generation = 0;
};

struct TargetDescriptor {
    PixelSize extent{};
    TargetFormat format = TargetFormat::Rgba8SrgbEncoded;
    TargetAlpha alpha = TargetAlpha::Opaque;
};

// A typed move-only lease of one output texture owned by the renderer.
// Only the renderer creates targets (the host-facing acquisition of this
// phase); application consumers receive and pass them. A target is valid
// for its renderer's lifetime and one frame pipeline at a time; the lease
// and the resources it references remain alive until GPU work that last
// touched it completes, after which destruction retires it.
class RenderTarget {
public:
    FLUIDO_API RenderTarget();
    FLUIDO_API RenderTarget(RenderTarget&&) noexcept;
    FLUIDO_API RenderTarget& operator=(RenderTarget&&) noexcept;
    FLUIDO_API ~RenderTarget();

    bool is_valid() const noexcept { return impl_ != nullptr; }
    FLUIDO_API const TargetMetadata& metadata() const noexcept;

private:
    friend class Renderer;
    // The backend seam constructs the borrowed native presentation
    // targets (see detail::RendererBackendSeam above).
    friend class detail::RendererBackendSeam;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Per-render correctness and quality controls. background is the color the
// scene composites over when the target is opaque. Quality tiers beyond
// correctness bounds join in the material phase.
struct RenderOptions {
    Color background = Color::from_linear(0.0F, 0.0F, 0.0F, 1.0F);
};

// Durable measurements of one submitted render, recorded by the renderer:
// target pixels inside the effective damage (the repainted area), the
// number of render passes opened, resource uploads issued and draw calls
// encoded. No timing values are claimed in this phase: the pinned backend
// exposes no verified timestamp period.
struct RenderStats {
    std::uint64_t damaged_pixels = 0;
    std::uint32_t render_passes = 0;
    std::uint32_t uploads = 0;
    std::uint32_t draws = 0;
};

// A successful render() result. It records the submission token and the
// render statistics; success means the GPU work was submitted, not that a
// display presented it. GPU completion is observed by the renderer when it
// retires resources.
class Submission {
public:
    Submission() = default;

    bool is_valid() const noexcept { return token_ != 0; }
    std::uint64_t token() const noexcept { return token_; }
    const RenderStats& stats() const noexcept { return stats_; }

private:
    friend class Renderer;
    // The backend seam records the stats of the composited embedding
    // renders through the same path (see detail::RendererBackendSeam).
    friend class detail::RendererBackendSeam;
    std::uint64_t token_ = 0;
    RenderStats stats_{};
};

// Readback result of Renderer::read_pixels: the target's stored bytes
// copied out of GPU memory, in the target's format and alpha convention.
struct CapturedImage {
    PixelSize size{};
    TargetFormat format = TargetFormat::Rgba8SrgbEncoded;
    TargetAlpha alpha = TargetAlpha::Opaque;
    std::vector<std::byte> data{};
};

// Luminance statistics of one target region (the BT.601 luma mean and
// standard deviation over an 8x8 grid), produced by the debug luminance
// measurement shader. Values are in the target's stored encoding.
struct LuminanceStatistics {
    double mean = 0.0;
    double deviation = 0.0;
};

// The single graphics engine: owns the private GPU device, queues and
// resources, consumes immutable RenderFrames and renders them into leased
// targets. One renderer instance is one device generation; device loss
// invalidates targets and images of that generation. All operations are
// owner-thread; cross-thread use is not part of this contract.
class Renderer {
public:
    FLUIDO_API static Result<std::unique_ptr<Renderer>> create();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    FLUIDO_API ~Renderer();

private:
    Renderer(); // constructed only by create()

public:

    // Generation of the device this renderer owns. Increments when the
    // device is lost; metadata of targets created before that carries the
    // old generation and render() rejects them.
    FLUIDO_API std::uint32_t device_generation() const noexcept;

    // Target acquisition for hosts (headless/offscreen in this phase).
    FLUIDO_API Result<RenderTarget> create_target(
        const TargetDescriptor& descriptor);

    // Image resources: validated, converted at this boundary and uploaded.
    FLUIDO_API Result<Image> create_image(const ImagePixels& pixels);
    // Releases an image; the GPU resource retires once submitted work that
    // references it completes. A stale or double release fails.
    FLUIDO_API Result<void> release_image(const Image& image);

    // Validates the frame and target (same extent, valid handles, current
    // device generation), renders the ordered scene into the persistent
    // per-surface scene storage, then writes the target through the single
    // output conversion. On failure the last successfully rendered scene is
    // preserved and the damage stays outstanding.
    FLUIDO_API Result<Submission> render(const RenderFrame& frame,
                                         RenderTarget& target,
                                         const RenderOptions& options = {});

    // Explicit blocking debug/headless readback of a target's stored bytes.
    // This is deliberately not part of normal rendering; it waits for the
    // GPU work of the renderer to complete.
    FLUIDO_API Result<CapturedImage> read_pixels(const RenderTarget& target);

    // Explicit blocking debug/headless luminance statistics of one region
    // of a target (target-space rect). The same availability policy as
    // read_pixels: never part of a normal frame.
    FLUIDO_API Result<LuminanceStatistics> read_luminance(
        const RenderTarget& target, const Rect& roi);

private:
    // Drains the pushed validation error scopes at the explicit blocking
    // points (readback, teardown); with log_only the outcome is only
    // reported.
    Result<void> drain_error_scopes(bool log_only);

    // The pinned backend seam (embedding adoption, the native presentation
    // target factory and the authorized external-backdrop route); see the
    // declaration of detail::RendererBackendSeam above.
    friend class detail::RendererBackendSeam;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido
