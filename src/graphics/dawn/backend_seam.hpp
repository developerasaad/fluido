// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend seam of the graphics domain, declared opaque in the
// public renderer header (<fluido/graphics/renderer.hpp> names
// fluido::detail::RendererBackendSeam). Two consumers reach the renderer's
// device context through exactly these functions and nothing else
// (ARCHITECTURE.txt sections 2 and 7.3):
//   - src/platform/linux/presentation.cpp, for the native presentation
//     target factory (the Wayland surface session);
//   - src/embedding/dawn.cpp, for the opt-in trusted-compositor route
//     (device adoption, external texture leases and the composited render).
// No native Dawn type crosses any public header.

#include <fluido/foundation/error.hpp>
#include <fluido/graphics/renderer.hpp>

#include "handles.hpp"

#include <memory>

namespace fluido::graphics::dawn_backend {

// The result of the adoption factory: keeps the pinned types inside the
// private backend.
struct AdoptionOutcome {
    Result<std::unique_ptr<Renderer>> renderer;
};

} // namespace fluido::graphics::dawn_backend

namespace fluido::detail {

class RendererBackendSeam {
public:
    // Creates the renderer on adopted pinned Dawn references. The caller
    // keeps its handles; the renderer retains its own references for its
    // lifetime. Exact-build compatibility (the same pinned Dawn instance
    // that produced the handles) is the caller's documented contract.
    [[nodiscard]] static graphics::dawn_backend::AdoptionOutcome
    create_renderer_adopted(WGPUInstance instance, WGPUAdapter adapter,
                            WGPUDevice device, WGPUQueue queue);

    // The renderer's context (the embedding import surface and the native
    // presentation session both use the same device the renderer owns).
    static WGPUInstance instance_of(Renderer& renderer);
    static WGPUAdapter adapter_of(Renderer& renderer);
    static WGPUDevice device_of(Renderer& renderer);
    static WGPUQueue queue_of(Renderer& renderer);

    // Wraps one externally owned output texture (an acquired swapchain
    // image) into a borrowed render-target lease; the texture itself is
    // never released by the lease.
    [[nodiscard]] static Result<RenderTarget> wrap_native_target(
        Renderer& renderer, WGPUTexture texture,
        const TargetDescriptor& descriptor);

    // One composited-mode render of the embedding host
    // (ARCHITECTURE.txt section 7.2): the persistent scene of the frame's
    // surface is seeded from the authorized imported backdrop view, the
    // frame's ordinary passes render over it and the single output
    // conversion replaces the granted region of the target exactly once.
    // The bind group must be the source-layout group of the imported view
    // with the renderer's linear sampler.
    [[nodiscard]] static Result<Submission> render_composited(
        Renderer& renderer, const RenderFrame& frame, RenderTarget& target,
        const RenderOptions& options, WGPUTextureView backdrop_view,
        WGPUBindGroup backdrop_group);

    // The source-layout bind group of any sampled view the embedding needs
    // (the imported backdrop), using the renderer's shared linear sampler.
    [[nodiscard]] static graphics::dawn_backend::BindGroupHandle
    make_source_group(Renderer& renderer, WGPUTextureView view);

    // The isolated render entry the public Renderer::render delegates to
    // (the shared frame path lives below the private access boundary).
    [[nodiscard]] static Result<Submission> render_isolated(
        Renderer& renderer, const RenderFrame& frame, RenderTarget& target,
        const RenderOptions& options);

private:
    // The full render path shared by the isolated and composited entries;
    // a member of this class because it works through Renderer::Impl.
    [[nodiscard]] static Result<Submission> render_path(
        Renderer& self, const RenderFrame& frame, RenderTarget& target,
        const RenderOptions& options, WGPUTextureView backdrop_view,
        WGPUBindGroup backdrop_group);
};

} // namespace fluido::detail
