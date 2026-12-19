// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "readback.hpp"

#include <cstring>

namespace fluido::graphics::dawn_backend {

namespace {

struct MapRequest {
    WGPUMapAsyncStatus status = WGPUMapAsyncStatus_Error;
};

void on_mapped(WGPUMapAsyncStatus status, WGPUStringView, void* userdata1,
               void*) {
    static_cast<MapRequest*>(userdata1)->status = status;
}

void wait_future(WGPUInstance instance, WGPUFuture future) {
    WGPUFutureWaitInfo info{};
    info.future = future;
    for (;;) {
        const WGPUWaitStatus status =
            wgpuInstanceWaitAny(instance, 1, &info, 1000'000'000ull);
        if (status == WGPUWaitStatus_TimedOut) {
            continue;
        }
        if (status != WGPUWaitStatus_Success) {
            return;
        }
        break;
    }
}

} // namespace

ReadbackOutcome read_target_pixels(WGPUInstance instance, WGPUDevice device,
                                    WGPUQueue queue, WGPUTexture texture,
                                    const TargetMetadata& metadata) {
    ReadbackOutcome outcome;
    const std::uint32_t bytes_per_texel =
        metadata.format == TargetFormat::Rgba16FloatLinear ? 8 : 4;
    const std::uint64_t bytes =
        metadata.extent.pixels() * bytes_per_texel;
    if (bytes == 0) {
        outcome.failure = "empty target extent";
        return outcome;
    }
    if (bytes > 256ull * 1024ull * 1024ull) {
        outcome.failure = "target readback exceeds the bounded size";
        return outcome;
    }

    BufferHandle buffer;
    {
        WGPUBufferDescriptor desc{};
        desc.label = sv("target-readback");
        desc.size = bytes;
        desc.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
        buffer = BufferHandle(wgpuDeviceCreateBuffer(device, &desc));
        if (!buffer) {
            outcome.failure = "readback buffer creation failed";
            return outcome;
        }
    }

    CommandEncoderHandle encoder;
    {
        WGPUCommandEncoderDescriptor desc{};
        desc.label = sv("target-readback-copy");
        encoder = CommandEncoderHandle(
            wgpuDeviceCreateCommandEncoder(device, &desc));
        if (!encoder) {
            outcome.failure = "readback encoder creation failed";
            return outcome;
        }
        WGPUTexelCopyTextureInfo source{};
        source.texture = texture;
        source.mipLevel = 0;
        source.origin = {0, 0, 0};
        source.aspect = WGPUTextureAspect_All;
        WGPUTexelCopyBufferInfo destination{};
        destination.buffer = buffer.get();
        destination.layout.offset = 0;
        destination.layout.bytesPerRow = metadata.extent.width * bytes_per_texel;
        destination.layout.rowsPerImage = metadata.extent.height;
        const WGPUExtent3D copy_size{metadata.extent.width,
                                     metadata.extent.height, 1};
        wgpuCommandEncoderCopyTextureToBuffer(encoder.get(), &source,
                                              &destination, &copy_size);
        CommandBufferScope commands(
            wgpuCommandEncoderFinish(encoder.get(), nullptr));
        if (!commands.get()) {
            outcome.failure = "readback command encoding failed";
            return outcome;
        }
        WGPUCommandBuffer command = commands.get();
        wgpuQueueSubmit(queue, 1, &command);
    }

    MapRequest mapped;
    WGPUBufferMapCallbackInfo map_info{};
    map_info.mode = WGPUCallbackMode_WaitAnyOnly;
    map_info.callback = &on_mapped;
    map_info.userdata1 = &mapped;
    const WGPUFuture map_future =
        wgpuBufferMapAsync(buffer.get(), WGPUMapMode_Read, 0, bytes, map_info);
    wait_future(instance, map_future);
    if (mapped.status != WGPUMapAsyncStatus_Success) {
        outcome.failure = "readback buffer map failed";
        return outcome;
    }
    const void* data =
        wgpuBufferGetConstMappedRange(buffer.get(), 0, bytes);
    if (data == nullptr) {
        outcome.failure = "readback mapped range unavailable";
        return outcome;
    }
    outcome.bytes.assign(static_cast<const std::byte*>(data),
                         static_cast<const std::byte*>(data) + bytes);
    wgpuBufferUnmap(buffer.get());
    outcome.ok = true;
    return outcome;
}

} // namespace fluido::graphics::dawn_backend
