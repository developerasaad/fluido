// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend header of the graphics domain: typed RAII owners for the
// pinned Dawn C API objects. Only the renderer backend includes this; the
// public headers carry no Dawn type.

#include <webgpu/webgpu.h>

namespace fluido::graphics::dawn_backend {

// Releases one Dawn object with its wgpuXxxRelease function.
template <class Handle, void (*Release)(Handle)>
struct WgpuHandle {
    WgpuHandle() = default;
    explicit WgpuHandle(Handle handle) : handle_(handle) {}
    WgpuHandle(WgpuHandle&& other) noexcept
        : handle_(other.release_and_get()) {}
    WgpuHandle& operator=(WgpuHandle&& other) noexcept {
        if (this != &other) {
            reset();
            handle_ = other.release_and_get();
        }
        return *this;
    }
    WgpuHandle(const WgpuHandle&) = delete;
    WgpuHandle& operator=(const WgpuHandle&) = delete;
    ~WgpuHandle() { reset(); }

    Handle get() const noexcept { return handle_; }
    explicit operator bool() const noexcept { return handle_ != nullptr; }
    Handle release_and_get() noexcept {
        const Handle handle = handle_;
        handle_ = nullptr;
        return handle;
    }
    void reset() {
        if (handle_ != nullptr) {
            Release(handle_);
            handle_ = nullptr;
        }
    }

private:
    Handle handle_ = nullptr;
};

using InstanceHandle = WgpuHandle<WGPUInstance, &wgpuInstanceRelease>;
using AdapterHandle = WgpuHandle<WGPUAdapter, &wgpuAdapterRelease>;
using DeviceHandle = WgpuHandle<WGPUDevice, &wgpuDeviceRelease>;
using QueueHandle = WgpuHandle<WGPUQueue, &wgpuQueueRelease>;
using SurfaceHandle = WgpuHandle<WGPUSurface, &wgpuSurfaceRelease>;
using SharedTextureMemoryHandle =
    WgpuHandle<WGPUSharedTextureMemory, &wgpuSharedTextureMemoryRelease>;
using SharedFenceHandle =
    WgpuHandle<WGPUSharedFence, &wgpuSharedFenceRelease>;
using ShaderModuleHandle = WgpuHandle<WGPUShaderModule, &wgpuShaderModuleRelease>;
using RenderPipelineHandle =
    WgpuHandle<WGPURenderPipeline, &wgpuRenderPipelineRelease>;
using ComputePipelineHandle =
    WgpuHandle<WGPUComputePipeline, &wgpuComputePipelineRelease>;
using BindGroupLayoutHandle =
    WgpuHandle<WGPUBindGroupLayout, &wgpuBindGroupLayoutRelease>;
using BindGroupHandle = WgpuHandle<WGPUBindGroup, &wgpuBindGroupRelease>;
using PipelineLayoutHandle =
    WgpuHandle<WGPUPipelineLayout, &wgpuPipelineLayoutRelease>;
using TextureHandle = WgpuHandle<WGPUTexture, &wgpuTextureRelease>;
using TextureViewHandle = WgpuHandle<WGPUTextureView, &wgpuTextureViewRelease>;
using SamplerHandle = WgpuHandle<WGPUSampler, &wgpuSamplerRelease>;
using BufferHandle = WgpuHandle<WGPUBuffer, &wgpuBufferRelease>;
using CommandEncoderHandle =
    WgpuHandle<WGPUCommandEncoder, &wgpuCommandEncoderRelease>;

// A raw render pass encoder or command buffer with unconditional release;
// not default-constructible because the API returns them non-null or not
// at all.
class PassEncoderScope {
public:
    explicit PassEncoderScope(WGPURenderPassEncoder encoder)
        : encoder_(encoder) {}
    PassEncoderScope(PassEncoderScope&& other) noexcept
        : encoder_(other.encoder_) {
        other.encoder_ = nullptr;
    }
    PassEncoderScope(const PassEncoderScope&) = delete;
    PassEncoderScope& operator=(const PassEncoderScope&) = delete;
    ~PassEncoderScope() { reset(); }

    WGPURenderPassEncoder get() const noexcept { return encoder_; }
    void end() {
        if (encoder_ != nullptr) {
            wgpuRenderPassEncoderEnd(encoder_);
            reset();
        }
    }

private:
    void reset() {
        if (encoder_ != nullptr) {
            wgpuRenderPassEncoderRelease(encoder_);
            encoder_ = nullptr;
        }
    }
    WGPURenderPassEncoder encoder_ = nullptr;
};

class CommandBufferScope {
public:
    explicit CommandBufferScope(WGPUCommandBuffer buffer) : buffer_(buffer) {}
    CommandBufferScope(CommandBufferScope&& other) noexcept
        : buffer_(other.buffer_) {
        other.buffer_ = nullptr;
    }
    CommandBufferScope(const CommandBufferScope&) = delete;
    CommandBufferScope& operator=(const CommandBufferScope&) = delete;
    ~CommandBufferScope() { reset(); }

    WGPUCommandBuffer get() const noexcept { return buffer_; }

private:
    void reset() {
        if (buffer_ != nullptr) {
            wgpuCommandBufferRelease(buffer_);
            buffer_ = nullptr;
        }
    }
    WGPUCommandBuffer buffer_ = nullptr;
};

// String view of a NUL-terminated label.
inline WGPUStringView sv(const char* text) {
    return WGPUStringView{text, WGPU_STRLEN};
}

} // namespace fluido::graphics::dawn_backend
