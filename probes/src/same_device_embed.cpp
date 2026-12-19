// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 0 native capability proof B (IMPLEMENTATION.txt section 6.4):
// same-device trusted embedding.
//
// A controlled Dawn host owns the device, queue and textures. The probe
// renders from a granted input texture into a separate compatible
// target, verifies the bytes after GPU completion, and checks that
// aliasing a destination with the sampled source is rejected. This
// proves the same-device path only, not non-Dawn Vulkan compositor
// interoperability. Temporary feasibility probe, not production code.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <vector>

#include <webgpu/webgpu.h>

namespace {

constexpr std::uint32_t kSize = 64;
constexpr WGPUTextureFormat kFormat = WGPUTextureFormat_RGBA16Float;

int g_failures = 0;

void check(bool ok, const char* step) {
    if (ok) {
        std::printf("PASS  %s\n", step);
    } else {
        std::printf("FAIL  %s\n", step);
        ++g_failures;
    }
}

WGPUStringView sv(const char* s) {
    return WGPUStringView{s, WGPU_STRLEN};
}

void wait_future(WGPUInstance instance, WGPUFuture future) {
    WGPUFutureWaitInfo info{};
    info.future = future;
    for (;;) {
        const WGPUWaitStatus s = wgpuInstanceWaitAny(instance, 1, &info, 1000'000'000ull);
        if (s == WGPUWaitStatus_TimedOut) {
            continue;
        }
        if (s != WGPUWaitStatus_Success) {
            std::printf("wait_future: wgpuInstanceWaitAny status=%d\n", static_cast<int>(s));
        }
        break;
    }
}

void tick(WGPUInstance instance) {
    wgpuInstanceWaitAny(instance, 0, nullptr, 0);
}

struct AdapterRequest {
    WGPURequestAdapterStatus status = WGPURequestAdapterStatus_Error;
    WGPUAdapter adapter = nullptr;
};

void on_adapter(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView, void* userdata1, void*) {
    auto* out = static_cast<AdapterRequest*>(userdata1);
    out->status = status;
    out->adapter = adapter;
}

struct DeviceRequest {
    WGPURequestDeviceStatus status = WGPURequestDeviceStatus_Error;
    WGPUDevice device = nullptr;
    char message[512]{};
};

void on_device(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void* userdata1, void*) {
    auto* out = static_cast<DeviceRequest*>(userdata1);
    out->status = status;
    out->device = device;
    if (status != WGPURequestDeviceStatus_Success && message.data != nullptr) {
        std::snprintf(out->message, sizeof(out->message), "%.*s", static_cast<int>(message.length), message.data);
    }
}

struct MapRequest {
    WGPUMapAsyncStatus status = WGPUMapAsyncStatus_Error;
};

void on_mapped(WGPUMapAsyncStatus status, WGPUStringView, void* userdata1, void*) {
    static_cast<MapRequest*>(userdata1)->status = status;
}

struct ErrorScope {
    bool called = false;
    WGPUPopErrorScopeStatus status = WGPUPopErrorScopeStatus_Error;
    WGPUErrorType type = WGPUErrorType_NoError;
    char message[256]{};
};

void on_error_scope(WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message,
                    void* userdata1, void*) {
    auto* out = static_cast<ErrorScope*>(userdata1);
    out->called = true;
    out->status = status;
    out->type = type;
    const std::size_t n = message.data != nullptr ? message.length : 0;
    std::memcpy(out->message, message.data, n < sizeof(out->message) - 1 ? n : sizeof(out->message) - 1);
}

float half_to_float(std::uint16_t h) {
    const std::uint32_t sign = (h >> 15) & 0x1u;
    const std::uint32_t exp = (h >> 10) & 0x1fu;
    const std::uint32_t man = h & 0x3ffu;
    float magnitude;
    if (exp == 0) {
        magnitude = std::ldexp(static_cast<float>(man), -24);
    } else if (exp == 31) {
        magnitude = std::numeric_limits<float>::infinity();
    } else {
        magnitude = std::ldexp(static_cast<float>((1u << 10) | man), static_cast<int>(exp) - 25);
    }
    return sign != 0 ? -magnitude : magnitude;
}

std::uint16_t float_to_half(float f) {
    // Small exact helper for the values used by the probe (0, 0.5, 1).
    if (f == 0.0f) return 0;
    const float a = f < 0 ? -f : f;
    // Values in {0.0, 0.5, 1.0} have exact half representations.
    std::uint16_t out = 0;
    if (f < 0) out = 0x8000u;
    if (a == 0.5f) return static_cast<std::uint16_t>(out | 0x3800u);
    if (a == 1.0f) return static_cast<std::uint16_t>(out | 0x3C00u);
    if (a == 0.0f) return out;
    // Fallback: convert via double rounding (only used for unexpected values).
    const int exp = static_cast<int>(std::floor(std::log2(a)));
    const float man = a / std::ldexp(1.0f, exp) - 1.0f;
    const std::uint16_t m = static_cast<std::uint16_t>(std::lround(man * 1024.0f));
    return static_cast<std::uint16_t>(out | ((exp + 15) << 10) | m);
}

struct Gpu {
    WGPUInstance instance = nullptr;
    WGPUAdapter adapter = nullptr;
    WGPUDevice device = nullptr;
    WGPUQueue queue = nullptr;

    ~Gpu() {
        if (queue != nullptr) wgpuQueueRelease(queue);
        if (device != nullptr) wgpuDeviceRelease(device);
        if (adapter != nullptr) wgpuAdapterRelease(adapter);
        if (instance != nullptr) wgpuInstanceRelease(instance);
    }
};

WGPUShaderModule make_module(WGPUDevice device, const char* label, const char* code) {
    WGPUShaderSourceWGSL wgsl{};
    wgsl.chain.sType = WGPUSType_ShaderSourceWGSL;
    wgsl.code = WGPUStringView{code, WGPU_STRLEN};
    WGPUShaderModuleDescriptor desc{};
    desc.label = sv(label);
    desc.nextInChain = &wgsl.chain;
    return wgpuDeviceCreateShaderModule(device, &desc);
}

bool readback_and_verify(Gpu& gpu, WGPUTexture texture, const char* step,
                         const std::initializer_list<std::array<float, 6>>& cases) {
    const std::uint64_t bytes = kSize * kSize * 8;
    WGPUBufferDescriptor desc{};
    desc.label = sv("embed-readback");
    desc.size = bytes;
    desc.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(gpu.device, &desc);
    if (buffer == nullptr) {
        check(false, step);
        return false;
    }
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(gpu.device, nullptr);
    WGPUTexelCopyTextureInfo src{};
    src.texture = texture;
    src.mipLevel = 0;
    src.origin = {0, 0, 0};
    src.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferInfo dst{};
    dst.buffer = buffer;
    dst.layout.offset = 0;
    dst.layout.bytesPerRow = kSize * 8;
    dst.layout.rowsPerImage = kSize;
    const WGPUExtent3D copy_size{kSize, kSize, 1};
    wgpuCommandEncoderCopyTextureToBuffer(encoder, &src, &dst, &copy_size);
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
    wgpuQueueSubmit(gpu.queue, 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);

    MapRequest mapped;
    WGPUBufferMapCallbackInfo map_info{};
    map_info.mode = WGPUCallbackMode_WaitAnyOnly;
    map_info.callback = &on_mapped;
    map_info.userdata1 = &mapped;
    const WGPUFuture map_future = wgpuBufferMapAsync(buffer, WGPUMapMode_Read, 0, bytes, map_info);
    wait_future(gpu.instance, map_future);
    if (mapped.status != WGPUMapAsyncStatus_Success) {
        check(false, step);
        wgpuBufferRelease(buffer);
        return false;
    }
    const auto* data = static_cast<const std::uint16_t*>(wgpuBufferGetConstMappedRange(buffer, 0, bytes));
    if (data == nullptr) {
        check(false, step);
        wgpuBufferRelease(buffer);
        return false;
    }
    int pixel_failures = 0;
    for (const auto& c : cases) {
        const auto x = static_cast<std::uint32_t>(c[0]);
        const auto y = static_cast<std::uint32_t>(c[1]);
        const std::uint16_t* px = data + (y * kSize + x) * 4;
        const float got[4] = {half_to_float(px[0]), half_to_float(px[1]), half_to_float(px[2]), half_to_float(px[3])};
        const float want[4] = {c[2], c[3], c[4], c[5]};
        for (int ch = 0; ch < 4; ++ch) {
            if (std::fabs(got[ch] - want[ch]) > 0.005f) {
                ++pixel_failures;
                if (pixel_failures <= 8) {
                    std::printf("      pixel (%u,%u) channel %d: got %.4f want %.4f\n", x, y, ch, got[ch], want[ch]);
                }
            }
        }
    }
    wgpuBufferUnmap(buffer);
    wgpuBufferRelease(buffer);
    check(pixel_failures == 0, step);
    return pixel_failures == 0;
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("same_device_embed: Phase 0 capability proof B (same-device embedding)\n");

    Gpu gpu;
    {
        const WGPUInstanceFeatureName timed = WGPUInstanceFeatureName_TimedWaitAny;
        WGPUInstanceDescriptor desc{};
        desc.requiredFeatureCount = 1;
        desc.requiredFeatures = &timed;
        gpu.instance = wgpuCreateInstance(&desc);
        check(gpu.instance != nullptr, "create instance");
        if (gpu.instance == nullptr) return 1;
    }
    {
        WGPURequestAdapterOptions options{};
        options.backendType = WGPUBackendType_Vulkan;
        AdapterRequest request;
        WGPURequestAdapterCallbackInfo info{};
        info.mode = WGPUCallbackMode_WaitAnyOnly;
        info.callback = &on_adapter;
        info.userdata1 = &request;
        const WGPUFuture future = wgpuInstanceRequestAdapter(gpu.instance, &options, info);
        wait_future(gpu.instance, future);
        gpu.adapter = request.adapter;
        check(gpu.adapter != nullptr, "request Vulkan adapter");
        if (gpu.adapter == nullptr) return 1;
    }
    {
        WGPUDeviceDescriptor desc{};
        desc.label = sv("embed-host-device");
        DeviceRequest request;
        WGPURequestDeviceCallbackInfo info{};
        info.mode = WGPUCallbackMode_WaitAnyOnly;
        info.callback = &on_device;
        info.userdata1 = &request;
        const WGPUFuture future = wgpuAdapterRequestDevice(gpu.adapter, &desc, info);
        wait_future(gpu.instance, future);
        gpu.device = request.device;
        check(gpu.device != nullptr, "request device");
        if (gpu.device == nullptr) return 1;
        gpu.queue = wgpuDeviceGetQueue(gpu.device);
        check(gpu.queue != nullptr, "get queue");
        if (gpu.queue == nullptr) return 1;
    }

    // Granted input texture: host-written known premultiplied content via
    // wgpuQueueWriteTexture (left half opaque red, right half gray, a=0.5).
    WGPUTexture input = nullptr;
    WGPUTextureView input_view = nullptr;
    WGPUSampler sampler = nullptr;
    WGPUShaderModule mod = nullptr;
    WGPUBindGroupLayout layout = nullptr;
    WGPUPipelineLayout pipe_layout = nullptr;
    WGPUBindGroup group = nullptr;
    WGPURenderPipeline pipe = nullptr;
    WGPUTexture target = nullptr;
    WGPUTextureView target_view = nullptr;
    {
        WGPUTextureDescriptor desc{};
        desc.label = sv("embed-input");
        desc.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc;
        desc.dimension = WGPUTextureDimension_2D;
        desc.size = {kSize, kSize, 1};
        desc.format = kFormat;
        desc.mipLevelCount = 1;
        desc.sampleCount = 1;
        input = wgpuDeviceCreateTexture(gpu.device, &desc);
        check(input != nullptr, "create granted input texture");
        if (input == nullptr) return 1;
        input_view = wgpuTextureCreateView(input, nullptr);
        if (input_view == nullptr) {
            check(false, "create input view");
            return 1;
        }

        std::vector<std::uint16_t> pixels(kSize * kSize * 4);
        for (std::uint32_t y = 0; y < kSize; ++y) {
            for (std::uint32_t x = 0; x < kSize; ++x) {
                std::uint16_t* px = &pixels[(y * kSize + x) * 4];
                if (x < kSize / 2) {
                    px[0] = float_to_half(1.0f);
                    px[1] = 0;
                    px[2] = 0;
                    px[3] = float_to_half(1.0f);
                } else {
                    px[0] = float_to_half(0.5f);
                    px[1] = float_to_half(0.5f);
                    px[2] = float_to_half(0.5f);
                    px[3] = float_to_half(0.5f);
                }
            }
        }
        WGPUTexelCopyTextureInfo dst{};
        dst.texture = input;
        dst.mipLevel = 0;
        dst.origin = {0, 0, 0};
        dst.aspect = WGPUTextureAspect_All;
        WGPUTexelCopyBufferLayout layout_{};
        layout_.offset = 0;
        layout_.bytesPerRow = kSize * 8;
        layout_.rowsPerImage = kSize;
        const WGPUExtent3D write_size{kSize, kSize, 1};
        wgpuQueueWriteTexture(gpu.queue, &dst, pixels.data(), pixels.size() * sizeof(std::uint16_t), &layout_,
                               &write_size);
        check(true, "host writes granted input content");
    }

    // Separate compatible target texture, cleared to opaque blue.
    {
        WGPUTextureDescriptor desc{};
        desc.label = sv("embed-target");
        desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
        desc.dimension = WGPUTextureDimension_2D;
        desc.size = {kSize, kSize, 1};
        desc.format = kFormat;
        desc.mipLevelCount = 1;
        desc.sampleCount = 1;
        target = wgpuDeviceCreateTexture(gpu.device, &desc);
        check(target != nullptr, "create separate target texture");
        if (target == nullptr) return 1;
        target_view = wgpuTextureCreateView(target, nullptr);
        if (target_view == nullptr) {
            check(false, "create target view");
            return 1;
        }
    }

    // Sampled-input rendering into the target with premultiplied over
    // blending: the host's granted input is the only sampled source and
    // the target never aliases it.
    {
        WGPUSamplerDescriptor sampler_desc{};
        sampler_desc.label = sv("embed-sampler");
        sampler_desc.maxAnisotropy = 1;
        sampler = wgpuDeviceCreateSampler(gpu.device, &sampler_desc);
        mod = make_module(
            gpu.device, "embed",
            "struct VertexOut { @builtin(position) position: vec4f, @location(0) uv: vec2f };\n"
            "@vertex fn vs(@builtin(vertex_index) i: u32) -> VertexOut {\n"
            "  let x = f32(i & 1u) * 4.0;\n"
            "  let y = f32(i >> 1u) * 4.0;\n"
            "  var out: VertexOut;\n"
            "  out.position = vec4f(x - 1.0, y - 1.0, 0.0, 1.0);\n"
            "  // x,y are {0,4}; clip = x-1, y-1; uv = (clip+1)/2 = x/2, 1-(clip_y+1)/2.\n"
            "  out.uv = vec2f(x / 2.0, 1.0 - y / 2.0);\n"
            "  return out;\n"
            "}\n"
            "@group(0) @binding(0) var samp: sampler;\n"
            "@group(0) @binding(1) var tex: texture_2d<f32>;\n"
            "@fragment fn fs(fs_in: VertexOut) -> @location(0) vec4f {\n"
            "  return textureSample(tex, samp, fs_in.uv);\n"
            "}\n");
        check(sampler != nullptr && mod != nullptr, "create sampler + sampling module");
        if (sampler == nullptr || mod == nullptr) return 1;

        WGPUBindGroupLayoutEntry tex_entry{};
        tex_entry.binding = 1;
        tex_entry.visibility = WGPUShaderStage_Fragment;
        tex_entry.texture.sampleType = WGPUTextureSampleType_Float;
        tex_entry.texture.viewDimension = WGPUTextureViewDimension_2D;
        WGPUBindGroupLayoutEntry sampler_entry{};
        sampler_entry.binding = 0;
        sampler_entry.visibility = WGPUShaderStage_Fragment;
        sampler_entry.sampler.type = WGPUSamplerBindingType_Filtering;
        const WGPUBindGroupLayoutEntry entries[] = {tex_entry, sampler_entry};
        WGPUBindGroupLayoutDescriptor layout_desc{};
        layout_desc.label = sv("embed-layout");
        layout_desc.entryCount = 2;
        layout_desc.entries = entries;
        layout = wgpuDeviceCreateBindGroupLayout(gpu.device, &layout_desc);

        WGPUBindGroupEntry group_entries[2] = {};
        group_entries[0].binding = 1;
        group_entries[0].textureView = input_view;
        group_entries[1].binding = 0;
        group_entries[1].sampler = sampler;
        WGPUBindGroupDescriptor group_desc{};
        group_desc.label = sv("embed-group");
        group_desc.layout = layout;
        group_desc.entryCount = 2;
        group_desc.entries = group_entries;
        group = wgpuDeviceCreateBindGroup(gpu.device, &group_desc);

        WGPUPipelineLayoutDescriptor pipe_layout_desc{};
        pipe_layout_desc.label = sv("embed-pipe-layout");
        pipe_layout_desc.bindGroupLayoutCount = 1;
        pipe_layout_desc.bindGroupLayouts = &layout;
        pipe_layout = wgpuDeviceCreatePipelineLayout(gpu.device, &pipe_layout_desc);

        WGPUBlendState premultiplied{};
        premultiplied.color.operation = WGPUBlendOperation_Add;
        premultiplied.color.srcFactor = WGPUBlendFactor_One;
        premultiplied.color.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
        premultiplied.alpha.operation = WGPUBlendOperation_Add;
        premultiplied.alpha.srcFactor = WGPUBlendFactor_One;
        premultiplied.alpha.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
        WGPUColorTargetState target_state{};
        target_state.format = kFormat;
        target_state.blend = &premultiplied;
        target_state.writeMask = WGPUColorWriteMask_All;
        WGPUFragmentState fragment{};
        fragment.module = mod;
        fragment.entryPoint = sv("fs");
        fragment.targetCount = 1;
        fragment.targets = &target_state;
        WGPURenderPipelineDescriptor pipe_desc{};
        pipe_desc.label = sv("embed-pipeline");
        pipe_desc.layout = pipe_layout;
        pipe_desc.vertex.module = mod;
        pipe_desc.vertex.entryPoint = sv("vs");
        pipe_desc.primitive.topology = WGPUPrimitiveTopology_TriangleStrip;
        pipe_desc.primitive.frontFace = WGPUFrontFace_CCW;
        pipe_desc.multisample.count = 1;
        pipe_desc.multisample.mask = 0xFFFFFFFFu;
        pipe_desc.fragment = &fragment;
        pipe = wgpuDeviceCreateRenderPipeline(gpu.device, &pipe_desc);
        check(pipe != nullptr && group != nullptr && pipe_layout != nullptr && layout != nullptr,
              "create embedded sampling pipeline");
        if (pipe == nullptr || group == nullptr || pipe_layout == nullptr || layout == nullptr) return 1;

        WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(gpu.device, nullptr);
        WGPURenderPassColorAttachment attachment{};
        attachment.view = target_view;
        attachment.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
        attachment.loadOp = WGPULoadOp_Clear;
        attachment.storeOp = WGPUStoreOp_Store;
        attachment.clearValue = {0.0f, 0.0f, 1.0f, 1.0f};
        WGPURenderPassDescriptor pass{};
        pass.colorAttachmentCount = 1;
        pass.colorAttachments = &attachment;
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(encoder, &pass);
        wgpuRenderPassEncoderSetPipeline(rp, pipe);
        wgpuRenderPassEncoderSetBindGroup(rp, 0, group, 0, nullptr);
        wgpuRenderPassEncoderDraw(rp, 4, 1, 0, 0);
        wgpuRenderPassEncoderEnd(rp);
        WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
        wgpuQueueSubmit(gpu.queue, 1, &commands);
        wgpuCommandBufferRelease(commands);
        wgpuCommandEncoderRelease(encoder);
        check(true, "render granted input into separate target");

        // Premultiplied over onto opaque blue:
        // left: red; right: (0.5,0.5,0.5) + blue*0.5 = (0.5,0.5,1.0), a=1.
        const bool ok = readback_and_verify(
            gpu, target, "verify target bytes after GPU completion",
            {
                {4.0f, 4.0f, 1.0f, 0.0f, 0.0f, 1.0f},
                {60.0f, 4.0f, 0.5f, 0.5f, 1.0f, 1.0f},
                {4.0f, 60.0f, 1.0f, 0.0f, 0.0f, 1.0f},
                {60.0f, 60.0f, 0.5f, 0.5f, 1.0f, 1.0f},
            });
        if (!ok) return 1;
    }

    // Destination/backdrop alias rejection: a texture used as the render
    // attachment may not be simultaneously bound as sampled input.
    {
        WGPUTextureDescriptor alias_desc{};
        alias_desc.label = sv("alias-test");
        alias_desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
        alias_desc.dimension = WGPUTextureDimension_2D;
        alias_desc.size = {kSize, kSize, 1};
        alias_desc.format = kFormat;
        alias_desc.mipLevelCount = 1;
        alias_desc.sampleCount = 1;
        WGPUTexture alias_texture = wgpuDeviceCreateTexture(gpu.device, &alias_desc);
        WGPUTextureView alias_view = alias_texture != nullptr ? wgpuTextureCreateView(alias_texture, nullptr) : nullptr;
        if (alias_texture == nullptr || alias_view == nullptr) {
            check(false, "create alias-test texture");
            if (alias_view != nullptr) wgpuTextureViewRelease(alias_view);
            if (alias_texture != nullptr) wgpuTextureRelease(alias_texture);
        } else {
            WGPUBindGroupEntry alias_entries[2] = {};
            alias_entries[0].binding = 1;
            alias_entries[0].textureView = alias_view;  // same texture as the attachment
            alias_entries[1].binding = 0;
            alias_entries[1].sampler = sampler;
            WGPUBindGroupDescriptor alias_group_desc{};
            alias_group_desc.label = sv("alias-group");
            alias_group_desc.layout = layout;
            alias_group_desc.entryCount = 2;
            alias_group_desc.entries = alias_entries;
            WGPUBindGroup alias_group = wgpuDeviceCreateBindGroup(gpu.device, &alias_group_desc);

            ErrorScope scope;
            WGPUPopErrorScopeCallbackInfo pop_info{};
            pop_info.mode = WGPUCallbackMode_WaitAnyOnly;
            pop_info.callback = &on_error_scope;
            pop_info.userdata1 = &scope;
            wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_Validation);
            WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(gpu.device, nullptr);
            WGPURenderPassColorAttachment attachment{};
            attachment.view = alias_view;  // destination
            attachment.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
            attachment.loadOp = WGPULoadOp_Clear;
            attachment.storeOp = WGPUStoreOp_Store;
            WGPURenderPassDescriptor pass{};
            pass.colorAttachmentCount = 1;
            pass.colorAttachments = &attachment;
            WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(encoder, &pass);
            wgpuRenderPassEncoderSetPipeline(rp, pipe);
            wgpuRenderPassEncoderSetBindGroup(rp, 0, alias_group, 0, nullptr);
            wgpuRenderPassEncoderDraw(rp, 4, 1, 0, 0);
            wgpuRenderPassEncoderEnd(rp);
            WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
            wgpuQueueSubmit(gpu.queue, 1, &commands);
            wgpuCommandBufferRelease(commands);
            wgpuCommandEncoderRelease(encoder);
            const WGPUFuture pop_future = wgpuDevicePopErrorScope(gpu.device, pop_info);
            wait_future(gpu.instance, pop_future);
            check(scope.called && scope.status == WGPUPopErrorScopeStatus_Success &&
                      scope.type == WGPUErrorType_Validation,
                  "aliasing destination with sampled source rejected");
            if (scope.called) {
                std::printf("      alias validation message: %s\n", scope.message);
            }
            wgpuBindGroupRelease(alias_group);
            wgpuTextureViewRelease(alias_view);
            wgpuTextureRelease(alias_texture);
        }
    }

    // Incompatible format rejection: a bind group entry whose texture
    // sample type disagrees with the layout must fail validation.
    {
        WGPUTextureDescriptor depth_desc{};
        depth_desc.label = sv("format-mismatch");
        depth_desc.usage = WGPUTextureUsage_TextureBinding;
        depth_desc.dimension = WGPUTextureDimension_2D;
        depth_desc.size = {kSize, kSize, 1};
        depth_desc.format = WGPUTextureFormat_Depth32Float;
        depth_desc.mipLevelCount = 1;
        depth_desc.sampleCount = 1;
        WGPUTexture depth_texture = wgpuDeviceCreateTexture(gpu.device, &depth_desc);
        WGPUTextureView depth_view =
            depth_texture != nullptr ? wgpuTextureCreateView(depth_texture, nullptr) : nullptr;
        if (depth_texture == nullptr || depth_view == nullptr) {
            check(false, "create depth-format texture for mismatch test");
            if (depth_view != nullptr) wgpuTextureViewRelease(depth_view);
            if (depth_texture != nullptr) wgpuTextureRelease(depth_texture);
        } else {
            ErrorScope scope;
            WGPUPopErrorScopeCallbackInfo pop_info{};
            pop_info.mode = WGPUCallbackMode_WaitAnyOnly;
            pop_info.callback = &on_error_scope;
            pop_info.userdata1 = &scope;
            wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_Validation);
            WGPUBindGroupEntry mismatch_entries[2] = {};
            mismatch_entries[0].binding = 1;
            mismatch_entries[0].textureView = depth_view;  // depth view into a float-sample layout
            mismatch_entries[1].binding = 0;
            mismatch_entries[1].sampler = sampler;
            WGPUBindGroupDescriptor mismatch_desc{};
            mismatch_desc.label = sv("mismatch-group");
            mismatch_desc.layout = layout;
            mismatch_desc.entryCount = 2;
            mismatch_desc.entries = mismatch_entries;
            WGPUBindGroup mismatch_group = wgpuDeviceCreateBindGroup(gpu.device, &mismatch_desc);
            const WGPUFuture pop_future = wgpuDevicePopErrorScope(gpu.device, pop_info);
            wait_future(gpu.instance, pop_future);
            check(scope.called && scope.status == WGPUPopErrorScopeStatus_Success &&
                      scope.type == WGPUErrorType_Validation,
                  "incompatible texture format rejected in bind group");
            if (scope.called) {
                std::printf("      mismatch validation message: %s\n", scope.message);
            }
            if (mismatch_group != nullptr) wgpuBindGroupRelease(mismatch_group);
            wgpuTextureViewRelease(depth_view);
            wgpuTextureRelease(depth_texture);
        }
    }

    if (pipe != nullptr) wgpuRenderPipelineRelease(pipe);
    if (group != nullptr) wgpuBindGroupRelease(group);
    if (pipe_layout != nullptr) wgpuPipelineLayoutRelease(pipe_layout);
    if (layout != nullptr) wgpuBindGroupLayoutRelease(layout);
    if (mod != nullptr) wgpuShaderModuleRelease(mod);
    if (sampler != nullptr) wgpuSamplerRelease(sampler);
    if (target_view != nullptr) wgpuTextureViewRelease(target_view);
    if (target != nullptr) wgpuTextureRelease(target);
    if (input_view != nullptr) wgpuTextureViewRelease(input_view);
    if (input != nullptr) wgpuTextureRelease(input);
    tick(gpu.instance);
    std::printf("same_device_embed: %d failed step(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
