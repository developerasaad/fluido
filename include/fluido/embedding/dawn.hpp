// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// The opt-in trusted-compositor embedding interface
// (ARCHITECTURE.txt sections 5.1 and 7.3, IMPLEMENTATION.txt section
// 12.4). This is the one public header that names the pinned WGPU types,
// by design: a compositor host adopting Fluido's renderer passes its own
// Dawn objects here and receives the same rendering engine the ordinary
// hosts use. It installs only through the separate fluido::dawn_embedding
// interface target (with the matching pinned Dawn headers and link
// closure), never through the ordinary consumer target or the umbrella;
// no backend type leaks anywhere else in the public surface.
//
// Contracts this interface guarantees:
// - Adoption retains its own references of every passed handle; the host
//   keeps its originals and their lifetimes stay independent.
// - Drawing remains the same Renderer, Frame and material system; the
//   composited mode seeds the frame's scene from the authorized granted
//   backdrop and replaces the granted region exactly once (no double
//   blend of composited content).
// - The same-device route (textures of the host's own Dawn objects) and
//   the external DMA-BUF route are distinct capabilities with distinct
//   checks; an adapter without the import features reports them as
//   unsupported, never as a silent CPU copy.
// - File descriptors follow the Linux convention: every fd a caller
//   passes stays the caller's own (closed exactly once by its owner),
//   and every fd returned to the caller is owned by the caller.
// - Access synchronization uses the pinned shared-fence mechanism: the
//   acquire fence the producer signalled gates the read, and the release
//   export hands the producer the completion signal. No CPU waits block
//   the frame flow.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <fluido/foundation/error.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/graphics/renderer.hpp>

#include <webgpu/webgpu.h>

#ifndef FLUIDO_API
#define FLUIDO_API [[gnu::visibility("default")]]
#endif

namespace fluido::embedding {

class EmbeddedRenderer;
class ExternalBackdrop;
struct CompositorTarget;

// The adopted renderer: the entry of a trusted compositor host.
class EmbeddedRenderer {
public:
    // Adopts a compatible Dawn-native device through retained references
    // (each handle gains its own reference for this renderer; the host
    // keeps its originals). The four handles must come from the exact
    // pinned Dawn build of this library (the same ABI that produced the
    // exported symbols); a mismatched build is the caller's contract
    // violation. The device's loss handling stays the host's
    // responsibility; this renderer observes it through the device
    // generation.
    FLUIDO_API static Result<std::unique_ptr<EmbeddedRenderer>> adopt(
        WGPUInstance instance, WGPUAdapter adapter, WGPUDevice device,
        WGPUQueue queue);

    EmbeddedRenderer(const EmbeddedRenderer&) = delete;
    EmbeddedRenderer& operator=(const EmbeddedRenderer&) = delete;
    FLUIDO_API ~EmbeddedRenderer();

    // The same actual engine every host uses (the embedding host drives
    // the ordinary Renderer contract; no second renderer exists).
    FLUIDO_API Renderer& renderer() noexcept;

    // --- Capabilities -----------------------------------------------------
    // The honest capability set of the adopted adapter: every optional
    // route reports what the pin and the driver actually expose, never a
    // theoretical platform feature (the CI's software Vulkan adapter
    // reports no DMA-BUF import, the exact honest answer there).
    bool same_device_supported() const noexcept {
        return state_ != nullptr;
    }
    FLUIDO_API bool external_dmabuf_supported() const noexcept;
    FLUIDO_API bool syncfd_fence_supported() const noexcept;

private:
    friend class ExternalBackdrop;
    friend Result<Submission> render_composited(
        EmbeddedRenderer&, const RenderFrame&, const CompositorTarget&,
        const ExternalBackdrop&, const RenderOptions&);
    friend Result<Submission> render_composited_same_device(
        EmbeddedRenderer&, const RenderFrame&, const CompositorTarget&,
        WGPUTextureView, const RenderOptions&);
    EmbeddedRenderer();
    struct State;
    std::unique_ptr<State> state_;
};

// One plane of an external DMA-BUF import.
struct DmaBufPlane {
    // The file descriptor stays the caller's own (borrowed for the
    // import call only; the caller closes it exactly once).
    int fd = -1;
    std::uint64_t offset = 0;
    std::uint32_t stride = 0;
};

// The import descriptor of one external buffer.
struct DmaBufImport {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // The DRM fourcc and modifier of the buffer.
    std::uint32_t drm_format = 0;
    std::uint64_t drm_modifier = 0;
    std::vector<DmaBufPlane> planes;

    bool is_valid() const noexcept {
        return width != 0 && height != 0 && !planes.empty();
    }
};

// The descriptor of the compositor's output region (the granted target):
// the host's own texture on the adopted device, with the convention the
// single output conversion encodes for.
struct CompositorTarget {
    WGPUTexture texture = nullptr;
    TargetFormat format =
        TargetFormat::Bgra8SrgbEncoded;
    TargetAlpha alpha = TargetAlpha::Opaque;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

// One granted external backdrop of a non-Dawn producer: the imported
// shared texture under its access lease. The acquire fence (a signalled
// sync-fd) gates the read; `release` ends the access and returns the
// release sync-fd for the producer. The granted image stays immutable
// until the release; it is never retained beyond the lease.
class ExternalBackdrop {
public:
    ExternalBackdrop() = default;
    ExternalBackdrop(const ExternalBackdrop&) = delete;
    ExternalBackdrop& operator=(const ExternalBackdrop&) = delete;
    FLUIDO_API ExternalBackdrop(ExternalBackdrop&& other) noexcept;
    FLUIDO_API ExternalBackdrop& operator=(ExternalBackdrop&& other)
        noexcept;
    FLUIDO_API ~ExternalBackdrop();

    // Imports the granted buffer and begins the read access under the
    // producer's acquire fence (the fd stays the caller's; -1 means the
    // buffer is already idle). An unsupported format/modifier/usage of
    // the driver is an explicit error, never a CPU copy fallback.
    FLUIDO_API static Result<ExternalBackdrop> import(
        EmbeddedRenderer& host, const DmaBufImport& import,
        int acquire_syncfd);

    bool is_valid() const noexcept { return lease_ != nullptr; }

    // The granted region in the buffer's own pixels (the whole import;
    // the host grants what it granted).
    PixelSize extent() const noexcept { return extent_; }

    // Ends the read access; the returned sync-fd is owned by the caller
    // (the producer waits on it before reusing the buffer); -1 when the
    // adapter cannot export the completion signal. After release the
    // backdrop is empty.
    FLUIDO_API Result<int> release();

private:
    friend class EmbeddedRenderer;
    friend Result<Submission> render_composited(
        EmbeddedRenderer&, const RenderFrame&, const CompositorTarget&,
        const ExternalBackdrop&, const RenderOptions&);
    friend Result<Submission> render_composited_same_device(
        EmbeddedRenderer&, const RenderFrame&, const CompositorTarget&,
        WGPUTextureView, const RenderOptions&);
    // The opaque access lease of the backend bridge (src/embedding/
    // dawn.cpp owns its definition: the imported texture, its sampled
    // view and the acquire fence under RAII).
    void* lease_ = nullptr;
    PixelSize extent_{};
};

// One composited-mode render of the embedding host
// (ARCHITECTURE.txt section 7.2): the frame's scene is seeded from the
// authorized backdrop, the frame's ordinary passes render over it and
// the single output conversion replaces the granted target region
// exactly once. The backdrop must not alias the target (the same
// underlying subresource is an explicit error). The output's GPU
// resources stay alive until the returned submission's completion
// contract; the caller hands the texture back to the compositor.
FLUIDO_API Result<Submission> render_composited(
    EmbeddedRenderer& host, const RenderFrame& frame,
    const CompositorTarget& target, const ExternalBackdrop& backdrop,
    const RenderOptions& options);

// The same-device variant: the granted backdrop is a view of one of the
// host's own textures on the adopted device (the trusted compositor's
// preceding scene snapshot). The host guarantees the image is immutable
// until the render completes (its own synchronization); the render never
// writes the backdrop.
FLUIDO_API Result<Submission> render_composited_same_device(
    EmbeddedRenderer& host, const RenderFrame& frame,
    const CompositorTarget& target,
    WGPUTextureView granted_backdrop,
    const RenderOptions& options);

} // namespace fluido::embedding
