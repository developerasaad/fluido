// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/embedding/dawn.hpp>

#include <utility>

#include "../graphics/dawn/backend_seam.hpp"
#include "../graphics/dawn/handles.hpp"
#include "../graphics/dawn/shared_texture.hpp"

namespace fluido::embedding {

using graphics::dawn_backend::BindGroupHandle;
using graphics::dawn_backend::ImportedTexture;
using graphics::dawn_backend::SharedFenceHandle;
using graphics::dawn_backend::TextureViewHandle;

// The adoption state: the adopted renderer plus the capability
// observations of the adapter.
struct EmbeddedRenderer::State {
    std::unique_ptr<Renderer> renderer;
    bool dmabuf_supported = false;
    bool syncfd_supported = false;
};

// The external backdrop's access lease: the imported shared texture, its
// sampled view and the acquire fence, each under the backend's RAII.
struct ExternalLease {
    ImportedTexture imported;
    TextureViewHandle view;
    SharedFenceHandle acquire_fence;
};

EmbeddedRenderer::EmbeddedRenderer() = default;
EmbeddedRenderer::~EmbeddedRenderer() = default;

Result<std::unique_ptr<EmbeddedRenderer>> EmbeddedRenderer::adopt(
    WGPUInstance instance, WGPUAdapter adapter, WGPUDevice device,
    WGPUQueue queue) {
    graphics::dawn_backend::AdoptionOutcome outcome =
        detail::RendererBackendSeam::create_renderer_adopted(
            instance, adapter, device, queue);
    if (!outcome.renderer.has_value()) {
        return std::unexpected(outcome.renderer.error());
    }
    std::unique_ptr<EmbeddedRenderer> host(new EmbeddedRenderer());
    host->state_ = std::make_unique<State>();
    host->state_->renderer = std::move(*outcome.renderer);

    // The capability query observes the adopted adapter: the import
    // routes exist only where the pin and the driver expose them (a
    // software adapter honestly reports none).
    host->state_->dmabuf_supported =
        wgpuAdapterHasFeature(
            adapter, WGPUFeatureName_SharedTextureMemoryDmaBuf) != 0;
    host->state_->syncfd_supported =
        wgpuAdapterHasFeature(adapter, WGPUFeatureName_SharedFenceSyncFD) !=
        0;
    return host;
}

Renderer& EmbeddedRenderer::renderer() noexcept {
    return *state_->renderer;
}

bool EmbeddedRenderer::external_dmabuf_supported() const noexcept {
    return state_ != nullptr && state_->dmabuf_supported;
}

bool EmbeddedRenderer::syncfd_fence_supported() const noexcept {
    return state_ != nullptr && state_->syncfd_supported;
}

// --- ExternalBackdrop ----------------------------------------------------------

ExternalBackdrop::ExternalBackdrop(ExternalBackdrop&& other) noexcept
    : lease_(other.lease_), extent_(other.extent_) {
    other.lease_ = nullptr;
    other.extent_ = PixelSize{};
}

ExternalBackdrop& ExternalBackdrop::operator=(
    ExternalBackdrop&& other) noexcept {
    if (this != &other) {
        this->~ExternalBackdrop();
        new (this) ExternalBackdrop(std::move(other));
    }
    return *this;
}

ExternalBackdrop::~ExternalBackdrop() {
    // The lease dies through its RAII owners. An open access destroyed
    // here never handed the producer a release fence: the grant contract
    // forbids that, so this happens only on the teardown path (a lost
    // device or a dying host), where the producer will not reuse the
    // granted buffer through the same device anyway.
    delete static_cast<ExternalLease*>(lease_);
    lease_ = nullptr;
}

Result<ExternalBackdrop> ExternalBackdrop::import(
    EmbeddedRenderer& host, const DmaBufImport& import,
    int acquire_syncfd) {
    if (host.state_ == nullptr || host.state_->renderer == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "ExternalBackdrop::import: no adopted renderer"));
    }
    if (!host.external_dmabuf_supported()) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "ExternalBackdrop::import: the adopted adapter has no "
            "DMA-BUF import capability (the external route needs a "
            "driver with external memory support; the same-device "
            "route remains available)"));
    }
    if (!import.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "ExternalBackdrop::import: the descriptor needs an extent "
            "and at least one plane"));
    }
    WGPUDevice device =
        detail::RendererBackendSeam::device_of(host.renderer());
    graphics::dawn_backend::DmaBufImport backend_import;
    backend_import.width = import.width;
    backend_import.height = import.height;
    backend_import.drm_format = import.drm_format;
    backend_import.drm_modifier = import.drm_modifier;
    backend_import.planes.reserve(import.planes.size());
    for (const DmaBufPlane& plane : import.planes) {
        if (plane.fd < 0) {
            return std::unexpected(Error(
                ErrorCode::InvalidArgument,
                "ExternalBackdrop::import: a plane fd must be open"));
        }
        backend_import.planes.push_back(
            {plane.fd, plane.offset, plane.stride});
    }

    ImportedTexture imported = graphics::dawn_backend::import_dmabuf_texture(
        device, backend_import);
    if (!imported.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "ExternalBackdrop::import: the driver rejected the "
            "format/modifier/usage of this buffer"));
    }

    // The begin-access acquire fence: the producer's signalled sync-fd
    // stays the caller's fd (the fence keeps its own reference).
    SharedFenceHandle acquire_fence;
    std::vector<WGPUSharedFence> acquire;
    if (acquire_syncfd >= 0) {
        acquire_fence = graphics::dawn_backend::import_syncfd_fence(
            device, acquire_syncfd);
        if (acquire_fence.get() == nullptr) {
            return std::unexpected(Error(
                ErrorCode::NativeFailure,
                "ExternalBackdrop::import: the acquire fence could "
                "not be imported"));
        }
        acquire.push_back(acquire_fence.get());
    }
    if (!imported.begin_access(std::move(acquire))) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "ExternalBackdrop::import: the read access could not "
            "begin"));
    }
    WGPUTextureView view = imported.create_view();
    if (view == nullptr) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure,
            "ExternalBackdrop::import: the sampled view failed"));
    }

    auto lease = std::make_unique<ExternalLease>();
    lease->imported = std::move(imported);
    lease->view = TextureViewHandle(view);
    lease->acquire_fence = std::move(acquire_fence);

    ExternalBackdrop backdrop;
    backdrop.lease_ = lease.release();
    backdrop.extent_ = PixelSize{import.width, import.height};
    return backdrop;
}

Result<int> ExternalBackdrop::release() {
    ExternalLease* lease = static_cast<ExternalLease*>(lease_);
    if (lease == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "release: the backdrop lease is empty"));
    }
    // The end access exports the shared memory's release fences; the
    // sync-fd adapter yields exactly the one completion signal.
    std::vector<WGPUSharedFence> released = lease->imported.end_access();
    int release_fd = -1;
    for (WGPUSharedFence fence : released) {
        release_fd =
            graphics::dawn_backend::export_syncfd_fence(fence);
        wgpuSharedFenceRelease(fence);
    }
    delete lease;
    lease_ = nullptr;
    extent_ = PixelSize{};
    if (release_fd < 0) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "release: the adapter cannot export a sync-fd completion "
            "signal"));
    }
    return release_fd;
}

// --- The composited renders ------------------------------------------------------

Result<Submission> render_composited(
    EmbeddedRenderer& host, const RenderFrame& frame,
    const CompositorTarget& target, const ExternalBackdrop& backdrop,
    const RenderOptions& options) {
    const ExternalLease* lease =
        static_cast<const ExternalLease*>(backdrop.lease_);
    if (host.state_ == nullptr || host.state_->renderer == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "render_composited: no adopted renderer"));
    }
    if (target.texture == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "render_composited: the output texture must be nonnull"));
    }
    if (target.width == 0 || target.height == 0) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "render_composited: the output extent must be nonempty"));
    }
    if (lease == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "render_composited: the backdrop lease must be live"));
    }
    // The alias rejection: a backdrop sampling the output's own texture
    // is a write-while-read (the host grants a separate image).
    if (lease->imported.texture() == target.texture) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "render_composited: the backdrop aliases the output "
            "texture"));
    }
    TargetDescriptor descriptor;
    descriptor.extent = PixelSize{target.width, target.height};
    descriptor.format = target.format;
    descriptor.alpha = target.alpha;
    Result<RenderTarget> wrapped =
        detail::RendererBackendSeam::wrap_native_target(
            host.renderer(), target.texture, descriptor);
    if (!wrapped.has_value()) {
        return std::unexpected(wrapped.error());
    }
    // The source bind group of the granted backdrop (the renderer's
    // shared linear sampler); the bind group stays alive for the
    // render's extent.
    BindGroupHandle group = detail::RendererBackendSeam::make_source_group(
        host.renderer(), lease->view.get());
    if (group.get() == nullptr) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure,
            "render_composited: the backdrop bind group failed"));
    }
    WGPUTextureView raw_view = lease->view.get();
    WGPUBindGroup raw_group = group.release_and_get();
    return detail::RendererBackendSeam::render_composited(
        host.renderer(), frame, *wrapped, options, raw_view, raw_group);
}

Result<Submission> render_composited_same_device(
    EmbeddedRenderer& host, const RenderFrame& frame,
    const CompositorTarget& target,
    WGPUTextureView granted_backdrop,
    const RenderOptions& options) {
    if (host.state_ == nullptr || host.state_->renderer == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "render_composited_same_device: no adopted renderer"));
    }
    if (target.texture == nullptr || granted_backdrop == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "render_composited_same_device: the output texture and the "
            "granted backdrop view must be nonnull"));
    }
    if (target.width == 0 || target.height == 0) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "render_composited_same_device: the output extent must be "
            "nonempty"));
    }
    TargetDescriptor descriptor;
    descriptor.extent = PixelSize{target.width, target.height};
    descriptor.format = target.format;
    descriptor.alpha = target.alpha;
    Result<RenderTarget> wrapped =
        detail::RendererBackendSeam::wrap_native_target(
            host.renderer(), target.texture, descriptor);
    if (!wrapped.has_value()) {
        return std::unexpected(wrapped.error());
    }
    BindGroupHandle group = detail::RendererBackendSeam::make_source_group(
        host.renderer(), granted_backdrop);
    if (group.get() == nullptr) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure,
            "render_composited_same_device: the backdrop bind group "
            "failed"));
    }
    WGPUBindGroup raw_group = group.release_and_get();
    return detail::RendererBackendSeam::render_composited(
        host.renderer(), frame, *wrapped, options, granted_backdrop,
        raw_group);
}

} // namespace fluido::embedding
