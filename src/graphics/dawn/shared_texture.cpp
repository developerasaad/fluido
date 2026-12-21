// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "shared_texture.hpp"

namespace fluido::graphics::dawn_backend {

ImportedTexture::ImportedTexture(ImportedTexture&&) noexcept = default;
ImportedTexture& ImportedTexture::operator=(ImportedTexture&&) noexcept =
    default;

ImportedTexture::~ImportedTexture() {
    // An import destroyed with an open access never handed the producer a
    // release fence; the grant contract forbids that, so this only happens
    // on the teardown path after a device failure, where the resources are
    // invalid anyway. Nothing is exported and the handles release below.
    access_open_ = false;
}

WGPUTextureView ImportedTexture::create_view() {
    if (texture_.get() == nullptr) {
        return nullptr;
    }
    return wgpuTextureCreateView(texture_.get(), nullptr);
}

bool ImportedTexture::begin_access(
    std::vector<WGPUSharedFence> acquire_fences) {
    if (memory_.get() == nullptr || texture_.get() == nullptr ||
        access_open_) {
        return false;
    }
    WGPUSharedTextureMemoryBeginAccessDescriptor begin{};
    begin.concurrentRead = false;
    begin.initialized = true;
    begin.fenceCount = acquire_fences.size();
    begin.fences = acquire_fences.empty() ? nullptr : acquire_fences.data();
    // Sync-fd fences are binary: the signaled values are all one.
    std::vector<std::uint64_t> signaled(acquire_fences.size(), 1);
    begin.signaledValueCount = acquire_fences.size();
    begin.signaledValues = signaled.empty() ? nullptr : signaled.data();
    const WGPUStatus status =
        wgpuSharedTextureMemoryBeginAccess(memory_.get(), texture_.get(),
                                           &begin);
    if (status != WGPUStatus_Success) {
        return false;
    }
    access_open_ = true;
    return true;
}

std::vector<WGPUSharedFence> ImportedTexture::end_access() {
    std::vector<WGPUSharedFence> released;
    if (memory_.get() == nullptr || texture_.get() == nullptr ||
        !access_open_) {
        return released;
    }
    WGPUSharedTextureMemoryEndAccessState end{};
    const WGPUStatus status =
        wgpuSharedTextureMemoryEndAccess(memory_.get(), texture_.get(), &end);
    access_open_ = false;
    if (status == WGPUStatus_Success) {
        // Own every returned fence reference.
        released.reserve(end.fenceCount);
        for (std::size_t i = 0; i < end.fenceCount; ++i) {
            released.push_back(end.fences[i]);
        }
        wgpuSharedTextureMemoryEndAccessStateFreeMembers(end);
    }
    return released;
}

ImportedTexture import_dmabuf_texture(WGPUDevice device,
                                      const DmaBufImport& import) {
    ImportedTexture result;
    if (device == nullptr || !import.is_valid()) {
        return result;
    }
    // The pinned C API takes the planes as a flat array.
    std::vector<WGPUSharedTextureMemoryDmaBufPlane> planes;
    planes.reserve(import.planes.size());
    for (const DmaBufPlane& plane : import.planes) {
        WGPUSharedTextureMemoryDmaBufPlane native{};
        native.fd = plane.fd;
        native.offset = plane.offset;
        native.stride = plane.stride;
        planes.push_back(native);
    }
    WGPUSharedTextureMemoryDmaBufDescriptor dmabuf{};
    dmabuf.chain.sType = WGPUSType_SharedTextureMemoryDmaBufDescriptor;
    dmabuf.size = {import.width, import.height, 1};
    dmabuf.drmFormat = import.drm_format;
    dmabuf.drmModifier = import.drm_modifier;
    dmabuf.planeCount = planes.size();
    dmabuf.planes = planes.data();
    WGPUSharedTextureMemoryDescriptor descriptor{};
    descriptor.label = sv("imported-dmabuf");
    descriptor.nextInChain = &dmabuf.chain;
    WGPUSharedTextureMemory memory =
        wgpuDeviceImportSharedTextureMemory(device, &descriptor);
    if (memory == nullptr) {
        return result;
    }
    result.memory_ = SharedTextureMemoryHandle(memory);

    if (wgpuSharedTextureMemoryGetProperties(
            memory, &result.properties_) != WGPUStatus_Success) {
        return {};
    }
    // The grant requires a sampled, renderable shared image; a memory that
    // cannot carry the composited render is not a usable backdrop.
    const WGPUTextureUsage needed = WGPUTextureUsage_TextureBinding |
                                    WGPUTextureUsage_RenderAttachment;
    if ((result.properties_.usage & needed) != needed) {
        return {};
    }
    WGPUTextureDescriptor texture_desc{};
    texture_desc.label = sv("imported-dmabuf-texture");
    texture_desc.usage = result.properties_.usage;
    texture_desc.dimension = WGPUTextureDimension_2D;
    texture_desc.size = result.properties_.size;
    texture_desc.format = result.properties_.format;
    texture_desc.mipLevelCount = 1;
    texture_desc.sampleCount = 1;
    WGPUTexture texture =
        wgpuSharedTextureMemoryCreateTexture(memory, &texture_desc);
    if (texture == nullptr) {
        return {};
    }
    result.texture_ = TextureHandle(texture);
    return result;
}

SharedFenceHandle import_syncfd_fence(WGPUDevice device, int fd) {
    if (device == nullptr || fd < 0) {
        return {};
    }
    WGPUSharedFenceSyncFDDescriptor sync_fd{};
    sync_fd.chain.sType = WGPUSType_SharedFenceSyncFDDescriptor;
    sync_fd.handle = fd;
    WGPUSharedFenceDescriptor descriptor{};
    descriptor.label = sv("imported-syncfd");
    descriptor.nextInChain = &sync_fd.chain;
    WGPUSharedFence fence = wgpuDeviceImportSharedFence(device, &descriptor);
    if (fence == nullptr) {
        return {};
    }
    return SharedFenceHandle(fence);
}

int export_syncfd_fence(WGPUSharedFence fence) {
    if (fence == nullptr) {
        return -1;
    }
    WGPUSharedFenceSyncFDExportInfo sync_fd{};
    sync_fd.chain.sType = WGPUSType_SharedFenceSyncFDExportInfo;
    WGPUSharedFenceExportInfo info{};
    info.nextInChain = &sync_fd.chain;
    wgpuSharedFenceExportInfo(fence, &info);
    if (info.type != WGPUSharedFenceType_SyncFD) {
        return -1;
    }
    // The exported fd is owned by the caller.
    return sync_fd.handle;
}

TextureViewHandle wrap_texture_view(WGPUTexture texture) {
    if (texture == nullptr) {
        return {};
    }
    return TextureViewHandle(wgpuTextureCreateView(texture, nullptr));
}

} // namespace fluido::graphics::dawn_backend
