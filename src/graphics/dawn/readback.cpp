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

struct PopOutcome {
    bool called = false;
    bool ok = true;
    char message[512]{};
};

void on_pop(WGPUPopErrorScopeStatus status, WGPUErrorType type,
            WGPUStringView message, void* userdata1, void*) {
    auto* out = static_cast<PopOutcome*>(userdata1);
    out->called = true;
    out->ok = status == WGPUPopErrorScopeStatus_Success &&
              type == WGPUErrorType_NoError;
    if (!out->ok && message.data != nullptr) {
        const std::size_t n = message.length < sizeof(out->message) - 1
                                  ? std::size_t(message.length)
                                  : sizeof(out->message) - 1;
        std::memcpy(out->message, message.data, n);
        out->message[n] = '\0';
    }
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

constexpr std::uint32_t kRowAlignment = 256;

std::uint32_t align_up(std::uint32_t value, std::uint32_t alignment) {
    return ((value + alignment - 1) / alignment) * alignment;
}

} // namespace

ReadbackOutcome read_target_pixels(WGPUInstance instance, WGPUDevice device,
                                   WGPUQueue queue, WGPUTexture texture,
                                   const TargetMetadata& metadata) {
    ReadbackOutcome outcome;
    const std::uint32_t bytes_per_texel =
        metadata.format == TargetFormat::Rgba16FloatLinear ? 8 : 4;
    const std::uint32_t width = metadata.extent.width;
    const std::uint32_t height = metadata.extent.height;
    if (width == 0 || height == 0) {
        outcome.failure = "empty target extent";
        return outcome;
    }
    // Texture-to-buffer copies require a row pitch aligned to 256; the
    // mapped rows are repacked into the tight pixel layout afterwards.
    const std::uint32_t pitch = align_up(width * bytes_per_texel, kRowAlignment);
    const std::uint64_t map_bytes =
        std::uint64_t(pitch) * (height - 1) + width * bytes_per_texel;
    if (map_bytes > 256ull * 1024ull * 1024ull) {
        outcome.failure = "target readback exceeds the bounded size";
        return outcome;
    }

    BufferHandle buffer;
    {
        WGPUBufferDescriptor desc{};
        desc.label = sv("target-readback");
        desc.size = map_bytes;
        desc.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
        buffer = BufferHandle(wgpuDeviceCreateBuffer(device, &desc));
        if (!buffer) {
            outcome.failure = "readback buffer creation failed";
            return outcome;
        }
    }

    // The readback commands run inside their own validation error scope,
    // drained in this call: the readback is the explicit blocking contract.
    wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
    {
        WGPUCommandEncoderDescriptor desc{};
        desc.label = sv("target-readback-copy");
        CommandEncoderHandle encoder(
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
        destination.layout.bytesPerRow = pitch;
        destination.layout.rowsPerImage = height;
        const WGPUExtent3D copy_size{width, height, 1};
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
    {
        PopOutcome pop;
        WGPUPopErrorScopeCallbackInfo pop_info{};
        pop_info.mode = WGPUCallbackMode_WaitAnyOnly;
        pop_info.callback = &on_pop;
        pop_info.userdata1 = &pop;
        const WGPUFuture pop_future =
            wgpuDevicePopErrorScope(device, pop_info);
        wait_future(instance, pop_future);
        if (pop.called && !pop.ok) {
            outcome.failure = std::string("readback failed validation: ") +
                              pop.message;
            return outcome;
        }
        if (!pop.called) {
            outcome.failure = "readback error scope outcome did not arrive";
            return outcome;
        }
    }

    MapRequest mapped;
    WGPUBufferMapCallbackInfo map_info{};
    map_info.mode = WGPUCallbackMode_WaitAnyOnly;
    map_info.callback = &on_mapped;
    map_info.userdata1 = &mapped;
    const WGPUFuture map_future =
        wgpuBufferMapAsync(buffer.get(), WGPUMapMode_Read, 0, map_bytes, map_info);
    wait_future(instance, map_future);
    if (mapped.status != WGPUMapAsyncStatus_Success) {
        outcome.failure = "readback buffer map failed";
        return outcome;
    }
    const auto* rows = static_cast<const std::byte*>(
        wgpuBufferGetConstMappedRange(buffer.get(), 0, map_bytes));
    if (rows == nullptr) {
        outcome.failure = "readback mapped range unavailable";
        return outcome;
    }
    outcome.bytes.resize(std::size_t(width) * height * bytes_per_texel);
    for (std::uint32_t y = 0; y < height; ++y) {
        std::memcpy(outcome.bytes.data() + std::size_t(y) * width * bytes_per_texel,
                    rows + std::size_t(y) * pitch,
                    std::size_t(width) * bytes_per_texel);
    }
    wgpuBufferUnmap(buffer.get());
    outcome.ok = true;
    return outcome;
}

namespace {

// Blocking map helper shared by the pixel readback; returns nullptr on a
// failed map.
const void* map_and_wait(WGPUInstance instance, WGPUBuffer buffer,
                         WGPUMapMode mode, std::uint64_t bytes) {
    struct MapRequest {
        WGPUMapAsyncStatus status = WGPUMapAsyncStatus_Error;
    };
    MapRequest request;
    WGPUBufferMapCallbackInfo info{};
    info.mode = WGPUCallbackMode_WaitAnyOnly;
    info.callback = [](WGPUMapAsyncStatus status, WGPUStringView, void* d1,
                       void*) {
        static_cast<MapRequest*>(d1)->status = status;
    };
    info.userdata1 = &request;
    const WGPUFuture future =
        wgpuBufferMapAsync(buffer, mode, 0, bytes, info);
    wait_future(instance, future);
    if (request.status != WGPUMapAsyncStatus_Success) {
        return nullptr;
    }
    return mode == WGPUMapMode_Read
               ? wgpuBufferGetConstMappedRange(buffer, 0, bytes)
               : wgpuBufferGetMappedRange(buffer, 0, bytes);
}

} // namespace

LuminanceOutcome measure_target_luminance(
    WGPUInstance instance, WGPUDevice device, WGPUQueue queue,
    const Pipelines& pipelines, WGPUTextureView measured, const Rect& roi,
    const PixelSize& extent) {
    LuminanceOutcome outcome;
    // Uniform record: roi (vec4) + tex_size (vec2) + padding to the
    // 16-byte uniform stride.
    float info_bytes[8] = {roi.left(), roi.top(), roi.right(),
                           roi.bottom(), float(extent.width),
                           float(extent.height), 0.0F, 0.0F};

    BufferHandle info_buffer;
    {
        WGPUBufferDescriptor desc{};
        desc.label = sv("luminance-info");
        desc.size = sizeof(info_bytes);
        desc.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
        info_buffer = BufferHandle(wgpuDeviceCreateBuffer(device, &desc));
        if (!info_buffer) {
            outcome.failure = "luminance info buffer creation failed";
            return outcome;
        }
    }
    // The statistics storage the compute shader writes; the readback maps
    // a separate staging buffer (MapRead combines with CopyDst only).
    BufferHandle stats_buffer;
    {
        WGPUBufferDescriptor desc{};
        desc.label = sv("luminance-stats");
        desc.size = 8;
        desc.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc;
        stats_buffer = BufferHandle(wgpuDeviceCreateBuffer(device, &desc));
        if (!stats_buffer) {
            outcome.failure = "luminance stats buffer creation failed";
            return outcome;
        }
    }
    BufferHandle staging_buffer;
    {
        WGPUBufferDescriptor desc{};
        desc.label = sv("luminance-staging");
        desc.size = 8;
        desc.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
        staging_buffer = BufferHandle(wgpuDeviceCreateBuffer(device, &desc));
        if (!staging_buffer) {
            outcome.failure = "luminance staging buffer creation failed";
            return outcome;
        }
    }
    wgpuQueueWriteBuffer(queue, info_buffer.get(), 0, info_bytes,
                          sizeof(info_bytes));

    BindGroupHandle group = pipelines.make_luminance_group(
        device, info_buffer.get(), stats_buffer.get(), measured,
        pipelines.nearest_sampler());
    if (!group) {
        outcome.failure = "luminance bind group creation failed";
        return outcome;
    }

    wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
    {
        WGPUCommandEncoderDescriptor desc{};
        desc.label = sv("luminance-measure");
        CommandEncoderHandle encoder(
            wgpuDeviceCreateCommandEncoder(device, &desc));
        if (!encoder) {
            outcome.failure = "luminance encoder creation failed";
            return outcome;
        }
        WGPUComputePassEncoder compute =
            wgpuCommandEncoderBeginComputePass(encoder.get(), nullptr);
        wgpuComputePassEncoderSetPipeline(compute, pipelines.luminance());
        wgpuComputePassEncoderSetBindGroup(compute, 3, group.get(), 0, nullptr);
        wgpuComputePassEncoderDispatchWorkgroups(compute, 1, 1, 1);
        wgpuComputePassEncoderEnd(compute);
        wgpuComputePassEncoderRelease(compute);
        wgpuCommandEncoderCopyBufferToBuffer(
            encoder.get(), stats_buffer.get(), 0, staging_buffer.get(), 0, 8);
        CommandBufferScope commands(
            wgpuCommandEncoderFinish(encoder.get(), nullptr));
        if (!commands.get()) {
            outcome.failure = "luminance command encoding failed";
            return outcome;
        }
        WGPUCommandBuffer command = commands.get();
        wgpuQueueSubmit(queue, 1, &command);
    }
    {
        PopOutcome pop;
        WGPUPopErrorScopeCallbackInfo pop_info{};
        pop_info.mode = WGPUCallbackMode_WaitAnyOnly;
        pop_info.callback = &on_pop;
        pop_info.userdata1 = &pop;
        const WGPUFuture pop_future =
            wgpuDevicePopErrorScope(device, pop_info);
        wait_future(instance, pop_future);
        if (pop.called && !pop.ok) {
            outcome.failure = std::string("luminance measure failed validation: ") +
                              pop.message;
            return outcome;
        }
        if (!pop.called) {
            outcome.failure = "luminance error scope outcome did not arrive";
            return outcome;
        }
    }
    const void* mapped = map_and_wait(instance, staging_buffer.get(),
                                      WGPUMapMode_Read, 8);
    if (mapped == nullptr) {
        outcome.failure = "luminance stats map failed";
        return outcome;
    }
    float stats[2] = {0.0F, 0.0F};
    std::memcpy(stats, mapped, sizeof(stats));
    wgpuBufferUnmap(staging_buffer.get());
    outcome.mean = double(stats[0]);
    outcome.deviation = double(stats[1]);
    outcome.ok = true;
    return outcome;
}

} // namespace fluido::graphics::dawn_backend
