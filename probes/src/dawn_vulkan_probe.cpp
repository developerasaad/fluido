// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 0 dependency proof (IMPLEMENTATION.txt section 6.3).
//
// Initializes the Vulkan backend through the pinned Dawn C API, queries
// adapter/features/limits, creates a device/queue and an RGBA16Float
// texture with the needed usages, compiles WGSL, submits an actual
// render, copies and reads back verified pixels, exercises sampling and
// premultiplied alpha in linear space, probes timestamp availability,
// and tears down cleanly. Every step is checked; a failed step aborts
// with a nonzero exit and a message naming the step. This is a
// temporary feasibility probe, not a parallel production engine.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <limits>

#include <webgpu/webgpu.h>

namespace {

constexpr std::uint32_t kSize = 64;
constexpr WGPUTextureFormat kSceneFormat = WGPUTextureFormat_RGBA16Float;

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

// Blocks until `future` completes using the TimedWaitAny instance feature.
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

// Pumps the instance once without blocking so completed work calls back.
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

struct ErrorScope {
    bool called = false;
    WGPUPopErrorScopeStatus status = WGPUPopErrorScopeStatus_Error;
    WGPUErrorType type = WGPUErrorType_NoError;
    char message[512]{};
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


void on_mapped(WGPUMapAsyncStatus status, WGPUStringView, void* userdata1, void*) {
    static_cast<MapRequest*>(userdata1)->status = status;
}

// Converts one IEEE-754 binary16 value to float. Finite values only are
// expected in the probe; infinities/NaN return a sentinel large value.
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
// Pops the open validation error scope; reports and records a failure when
// the guarded operation produced a validation error.
bool expect_no_error(Gpu& gpu, const char* step) {
    ErrorScope scope;
    WGPUPopErrorScopeCallbackInfo pop_info{};
    pop_info.mode = WGPUCallbackMode_WaitAnyOnly;
    pop_info.callback = &on_error_scope;
    pop_info.userdata1 = &scope;
    const WGPUFuture future = wgpuDevicePopErrorScope(gpu.device, pop_info);
    wait_future(gpu.instance, future);
    if (scope.called && scope.type != WGPUErrorType_NoError) {
        std::printf("FAIL  %s: validation error: %s\n", step, scope.message);
        ++g_failures;
        return false;
    }
    if (!scope.called) {
        std::printf("FAIL  %s: error scope callback did not fire\n", step);
        ++g_failures;
        return false;
    }
    return true;
}

// Owns every probe resource; destruction releases in reverse creation
// order, so every early return below is a clean teardown.
struct Resources {
    WGPUShaderModule pattern_mod = nullptr;
    WGPURenderPipeline pattern_pipe = nullptr;
    WGPUTexture scene = nullptr;
    WGPUTextureView scene_view = nullptr;

    ~Resources() {
        if (pattern_pipe != nullptr) wgpuRenderPipelineRelease(pattern_pipe);
        if (pattern_mod != nullptr) wgpuShaderModuleRelease(pattern_mod);
        if (scene_view != nullptr) wgpuTextureViewRelease(scene_view);
        if (scene != nullptr) wgpuTextureRelease(scene);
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

// Reads back `texture` and verifies (x, y, r, g, b, a) cases at the given
// sample points, comparing in float with half-precision tolerance.
bool readback_and_verify(Gpu& gpu, WGPUTexture texture, const char* step,
                         const std::initializer_list<std::array<float, 6>>& cases) {
    const std::uint64_t bytes = kSize * kSize * 8;  // RGBA16Float: 4 * 2 bytes
    WGPUBufferDescriptor desc{};
    desc.label = sv("probe-readback");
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
    std::printf("dawn_vulkan_probe: Phase 0 dependency proof\n");

    Gpu gpu;
    Resources res;

    // Instance with the TimedWaitAny feature used for all async waits.
    {
        const WGPUInstanceFeatureName timed = WGPUInstanceFeatureName_TimedWaitAny;
        WGPUInstanceDescriptor desc{};
        desc.requiredFeatureCount = 1;
        desc.requiredFeatures = &timed;
        gpu.instance = wgpuCreateInstance(&desc);
        check(gpu.instance != nullptr, "create instance (TimedWaitAny)");
        if (gpu.instance == nullptr) return 1;
    }

    // Adapter with the Vulkan backend forced: no silent fallback.
    {
        WGPURequestAdapterOptions options{};
        options.backendType = WGPUBackendType_Vulkan;
        options.powerPreference = WGPUPowerPreference_HighPerformance;
        AdapterRequest request;
        WGPURequestAdapterCallbackInfo info{};
        info.mode = WGPUCallbackMode_WaitAnyOnly;
        info.callback = &on_adapter;
        info.userdata1 = &request;
        const WGPUFuture future = wgpuInstanceRequestAdapter(gpu.instance, &options, info);
        wait_future(gpu.instance, future);
        check(request.status == WGPURequestAdapterStatus_Success && request.adapter != nullptr,
              "request Vulkan adapter");
        gpu.adapter = request.adapter;
        if (gpu.adapter == nullptr) return 1;
    }
    {
        WGPUAdapterInfo info{};
        if (wgpuAdapterGetInfo(gpu.adapter, &info) == WGPUStatus_Success) {
            std::printf(
                "adapter: vendor=%.*s architecture=%.*s device=%.*s\n"
                "backend=%d adapter-type=%d vendor-id=%u device-id=%u\n",
                static_cast<int>(info.vendor.length), info.vendor.data ? info.vendor.data : "",
                static_cast<int>(info.architecture.length), info.architecture.data ? info.architecture.data : "",
                static_cast<int>(info.device.length), info.device.data ? info.device.data : "",
                static_cast<int>(info.backendType), static_cast<int>(info.adapterType), info.vendorID, info.deviceID);
            check(info.backendType == WGPUBackendType_Vulkan, "adapter reports Vulkan backend");
            wgpuAdapterInfoFreeMembers(info);
        } else {
            check(false, "adapter info query");
        }
    }
    const bool timestamps = wgpuAdapterHasFeature(gpu.adapter, WGPUFeatureName_TimestampQuery);
    std::printf("adapter feature TimestampQuery: %s\n", timestamps ? "present" : "absent");
    std::printf("adapter feature Float32Filterable: %s\n",
                wgpuAdapterHasFeature(gpu.adapter, WGPUFeatureName_Float32Filterable) ? "present" : "absent");
    {
        WGPULimits limits{};
        if (wgpuAdapterGetLimits(gpu.adapter, &limits) == WGPUStatus_Success) {
            std::printf("limits: max-texture-dim-2d=%u max-buffer-size=%llu max-color-attachments=%u\n",
                        limits.maxTextureDimension2D,
                        static_cast<unsigned long long>(limits.maxBufferSize), limits.maxColorAttachments);
            check(limits.maxTextureDimension2D >= kSize, "limits allow 64x64 textures");
        } else {
            check(false, "adapter limits query");
        }
    }

    // Device and queue; timestamp feature requested only when present.
    {
        WGPUDeviceDescriptor desc{};
        desc.label = sv("fluido-phase0-probe");
        if (timestamps) {
            const WGPUFeatureName feature = WGPUFeatureName_TimestampQuery;
            desc.requiredFeatureCount = 1;
            desc.requiredFeatures = &feature;
        }
        DeviceRequest request;
        WGPURequestDeviceCallbackInfo info{};
        info.mode = WGPUCallbackMode_WaitAnyOnly;
        info.callback = &on_device;
        info.userdata1 = &request;
        const WGPUFuture future = wgpuAdapterRequestDevice(gpu.adapter, &desc, info);
        wait_future(gpu.instance, future);
        if (request.status != WGPURequestDeviceStatus_Success) {
            std::printf("      device request failed: %s\n", request.message);
        }
        check(request.status == WGPURequestDeviceStatus_Success && request.device != nullptr, "request device");
        gpu.device = request.device;
        if (gpu.device == nullptr) return 1;
        gpu.queue = wgpuDeviceGetQueue(gpu.device);
        check(gpu.queue != nullptr, "get queue");
        if (gpu.queue == nullptr) return 1;
    }

    // RGBA16Float scene texture with render, sampling and copy usages.
    {
        WGPUTextureDescriptor desc{};
        desc.label = sv("scene");
        desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc;
        desc.dimension = WGPUTextureDimension_2D;
        desc.size = {kSize, kSize, 1};
        desc.format = kSceneFormat;
        desc.mipLevelCount = 1;
        desc.sampleCount = 1;
        res.scene = wgpuDeviceCreateTexture(gpu.device, &desc);
        check(res.scene != nullptr, "create RGBA16Float texture (render|sample|copy)");
        if (res.scene == nullptr) return 1;
        res.scene_view = wgpuTextureCreateView(res.scene, nullptr);
        check(res.scene_view != nullptr, "create scene texture view");
        if (res.scene_view == nullptr) return 1;
    }

    // WGSL module: quadrant pattern with exact linear-light values.
    wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_Validation);
    res.pattern_mod = make_module(
        gpu.device, "pattern",
        "struct VertexOut { @builtin(position) position: vec4f };\n"
        "@vertex fn vs(@builtin(vertex_index) i: u32) -> VertexOut {\n"
        "  let x = f32(i & 1u) * 4.0;\n"
        "  let y = f32(i >> 1u) * 4.0;\n"
        "  return VertexOut(vec4f(x - 1.0, y - 1.0, 0.0, 1.0));\n"
        "}\n"
        "@fragment fn fs(@builtin(position) p: vec4f) -> @location(0) vec4f {\n"
        "  let left = p.x < 32.0;\n"
        "  let top = p.y < 32.0;\n"
        "  if (left && top) { return vec4f(1.0, 0.0, 0.0, 1.0); }\n"
        "  if (!left && top) { return vec4f(0.0, 1.0, 0.0, 1.0); }\n"
        "  if (left && !top) { return vec4f(0.0, 0.0, 1.0, 1.0); }\n"
        "  return vec4f(0.5, 0.5, 0.5, 0.5);\n"
        "}\n");
    check(res.pattern_mod != nullptr, "compile WGSL pattern module");
    if (res.pattern_mod == nullptr) return 1;
    {
        WGPUColorTargetState target{};
        target.format = kSceneFormat;
        target.writeMask = WGPUColorWriteMask_All;
        WGPUFragmentState fragment{};
        fragment.module = res.pattern_mod;
        fragment.entryPoint = sv("fs");
        fragment.targetCount = 1;
        fragment.targets = &target;
        WGPURenderPipelineDescriptor desc{};
        desc.label = sv("pattern-pipeline");
        desc.vertex.module = res.pattern_mod;
        desc.vertex.entryPoint = sv("vs");
        desc.primitive.topology = WGPUPrimitiveTopology_TriangleStrip;
        desc.primitive.frontFace = WGPUFrontFace_CCW;
        desc.multisample.count = 1;
        desc.multisample.mask = 0xFFFFFFFFu;
        desc.fragment = &fragment;
        res.pattern_pipe = wgpuDeviceCreateRenderPipeline(gpu.device, &desc);
        check(res.pattern_pipe != nullptr, "create pattern render pipeline");
        if (res.pattern_pipe == nullptr) return 1;
    }
    if (!expect_no_error(gpu, "pattern module + pipeline")) return 1;

    // Submit the actual render into the scene texture.
    wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_Validation);
    {
        WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(gpu.device, nullptr);
        WGPURenderPassColorAttachment attachment{};
        attachment.view = res.scene_view;
        attachment.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
        attachment.loadOp = WGPULoadOp_Clear;
        attachment.storeOp = WGPUStoreOp_Store;
        attachment.clearValue = {0.0f, 0.0f, 0.0f, 0.0f};
        WGPURenderPassDescriptor pass{};
        pass.colorAttachmentCount = 1;
        pass.colorAttachments = &attachment;
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(encoder, &pass);
        wgpuRenderPassEncoderSetPipeline(rp, res.pattern_pipe);
        wgpuRenderPassEncoderDraw(rp, 4, 1, 0, 0);
        wgpuRenderPassEncoderEnd(rp);
        WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
        wgpuQueueSubmit(gpu.queue, 1, &commands);
        wgpuCommandBufferRelease(commands);
        wgpuCommandEncoderRelease(encoder);
        check(true, "submit quadrant render");
    }
    if (!expect_no_error(gpu, "quadrant render submission")) return 1;

    // Copy, readback and pixel verification of the rendered pattern.
    {
        const bool ok = readback_and_verify(
            gpu, res.scene, "verify quadrant pixels in RGBA16Float",
            {
                {4.0f, 4.0f, 1.0f, 0.0f, 0.0f, 1.0f},
                {60.0f, 4.0f, 0.0f, 1.0f, 0.0f, 1.0f},
                {4.0f, 60.0f, 0.0f, 0.0f, 1.0f, 1.0f},
                {60.0f, 60.0f, 0.5f, 0.5f, 0.5f, 0.5f},
            });
        if (!ok) return 1;
    }

    // Sampling read + premultiplied alpha in linear space: render the
    // sampled scene onto a blue target with premultiplied-over blending.
    wgpuDevicePushErrorScope(gpu.device, WGPUErrorFilter_Validation);
    {
        struct BlendResources {
            ~BlendResources() {
                if (pipe != nullptr) wgpuRenderPipelineRelease(pipe);
                if (group != nullptr) wgpuBindGroupRelease(group);
                if (pipe_layout != nullptr) wgpuPipelineLayoutRelease(pipe_layout);
                if (layout != nullptr) wgpuBindGroupLayoutRelease(layout);
                if (sampler != nullptr) wgpuSamplerRelease(sampler);
                if (blend_mod != nullptr) wgpuShaderModuleRelease(blend_mod);
                if (target_view != nullptr) wgpuTextureViewRelease(target_view);
                if (target != nullptr) wgpuTextureRelease(target);
            }
            WGPURenderPipeline pipe = nullptr;
            WGPUBindGroup group = nullptr;
            WGPUPipelineLayout pipe_layout = nullptr;
            WGPUBindGroupLayout layout = nullptr;
            WGPUSampler sampler = nullptr;
            WGPUShaderModule blend_mod = nullptr;
            WGPUTextureView target_view = nullptr;
            WGPUTexture target = nullptr;
        } blend;

        WGPUTextureDescriptor target_desc{};
        target_desc.label = sv("premul-target");
        target_desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
        target_desc.dimension = WGPUTextureDimension_2D;
        target_desc.size = {kSize, kSize, 1};
        target_desc.format = kSceneFormat;
        target_desc.mipLevelCount = 1;
        target_desc.sampleCount = 1;
        blend.target = wgpuDeviceCreateTexture(gpu.device, &target_desc);
        if (blend.target != nullptr) blend.target_view = wgpuTextureCreateView(blend.target, nullptr);
        check(blend.target != nullptr && blend.target_view != nullptr, "create premultiplied-alpha target");
        if (blend.target == nullptr || blend.target_view == nullptr) return 1;

        WGPUSamplerDescriptor sampler_desc{};
        sampler_desc.label = sv("probe-sampler");
        sampler_desc.maxAnisotropy = 1;
        blend.sampler = wgpuDeviceCreateSampler(gpu.device, &sampler_desc);

        blend.blend_mod = make_module(
            gpu.device, "premul",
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
            "  // Samples the scene in linear light; the pipeline blend state\n"
            "  // performs premultiplied over: src + dst * (1 - src.a).\n"
            "  return textureSample(tex, samp, fs_in.uv);\n"
            "}\n");
        check(blend.sampler != nullptr && blend.blend_mod != nullptr, "create sampler + WGSL sampling module");
        if (blend.sampler == nullptr || blend.blend_mod == nullptr) return 1;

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
        layout_desc.label = sv("premul-layout");
        layout_desc.entryCount = 2;
        layout_desc.entries = entries;
        blend.layout = wgpuDeviceCreateBindGroupLayout(gpu.device, &layout_desc);

        WGPUBindGroupEntry group_entries[2] = {};
        group_entries[0].binding = 1;
        group_entries[0].textureView = res.scene_view;
        group_entries[1].binding = 0;
        group_entries[1].sampler = blend.sampler;
        WGPUBindGroupDescriptor group_desc{};
        group_desc.label = sv("premul-group");
        group_desc.layout = blend.layout;
        group_desc.entryCount = 2;
        group_desc.entries = group_entries;
        blend.group = wgpuDeviceCreateBindGroup(gpu.device, &group_desc);

        WGPUPipelineLayoutDescriptor pipe_layout_desc{};
        pipe_layout_desc.label = sv("premul-pipe-layout");
        pipe_layout_desc.bindGroupLayoutCount = 1;
        pipe_layout_desc.bindGroupLayouts = &blend.layout;
        blend.pipe_layout = wgpuDeviceCreatePipelineLayout(gpu.device, &pipe_layout_desc);

        WGPUBlendState premultiplied{};
        premultiplied.color.operation = WGPUBlendOperation_Add;
        premultiplied.color.srcFactor = WGPUBlendFactor_One;
        premultiplied.color.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
        premultiplied.alpha.operation = WGPUBlendOperation_Add;
        premultiplied.alpha.srcFactor = WGPUBlendFactor_One;
        premultiplied.alpha.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
        WGPUColorTargetState target_state{};
        target_state.format = kSceneFormat;
        target_state.writeMask = WGPUColorWriteMask_All;
        target_state.blend = &premultiplied;
        WGPUFragmentState fragment{};
        fragment.module = blend.blend_mod;
        fragment.entryPoint = sv("fs");
        fragment.targetCount = 1;
        fragment.targets = &target_state;
        WGPURenderPipelineDescriptor pipe_desc{};
        pipe_desc.label = sv("premul-pipeline");
        pipe_desc.layout = blend.pipe_layout;
        pipe_desc.vertex.module = blend.blend_mod;
        pipe_desc.vertex.entryPoint = sv("vs");
        pipe_desc.primitive.topology = WGPUPrimitiveTopology_TriangleStrip;
        pipe_desc.primitive.frontFace = WGPUFrontFace_CCW;
        pipe_desc.multisample.count = 1;
        pipe_desc.multisample.mask = 0xFFFFFFFFu;
        pipe_desc.fragment = &fragment;
        blend.pipe = wgpuDeviceCreateRenderPipeline(gpu.device, &pipe_desc);
        check(blend.pipe != nullptr && blend.group != nullptr && blend.pipe_layout != nullptr &&
                  blend.layout != nullptr,
              "create premultiplied sampling pipeline");
        if (blend.pipe == nullptr || blend.group == nullptr || blend.pipe_layout == nullptr ||
            blend.layout == nullptr) {
            return 1;
        }

        WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(gpu.device, nullptr);
        WGPURenderPassColorAttachment attachment{};
        attachment.view = blend.target_view;
        attachment.depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
        attachment.loadOp = WGPULoadOp_Clear;
        attachment.storeOp = WGPUStoreOp_Store;
        attachment.clearValue = {0.0f, 0.0f, 1.0f, 1.0f};  // opaque blue backdrop
        WGPURenderPassDescriptor pass{};
        pass.colorAttachmentCount = 1;
        pass.colorAttachments = &attachment;
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(encoder, &pass);
        wgpuRenderPassEncoderSetPipeline(rp, blend.pipe);
        wgpuRenderPassEncoderSetBindGroup(rp, 0, blend.group, 0, nullptr);
        wgpuRenderPassEncoderDraw(rp, 4, 1, 0, 0);
        wgpuRenderPassEncoderEnd(rp);
        WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
        wgpuQueueSubmit(gpu.queue, 1, &commands);
        wgpuCommandBufferRelease(commands);
        wgpuCommandEncoderRelease(encoder);
        check(true, "submit premultiplied sampling render");
        if (!expect_no_error(gpu, "premultiplied sampling pass")) return 1;

        // out = src + dst * (1 - src.a) onto opaque blue:
        const bool ok = readback_and_verify(
            gpu, blend.target, "verify linear-space premultiplied blend",
            {
                {4.0f, 4.0f, 1.0f, 0.0f, 0.0f, 1.0f},          // red over blue
                {60.0f, 4.0f, 0.0f, 1.0f, 0.0f, 1.0f},          // green over blue
                {4.0f, 60.0f, 0.0f, 0.0f, 1.0f, 1.0f},          // blue over blue
                {60.0f, 60.0f, 0.5f, 0.5f, 1.0f, 1.0f},         // half gray, a=0.5
            });
        if (!ok) return 1;
    }

    // Timestamp availability probe (no invented periods).
    if (timestamps) {
        WGPUQuerySetDescriptor query_desc{};
        query_desc.label = sv("probe-timestamps");
        query_desc.type = WGPUQueryType_Timestamp;
        query_desc.count = 2;
        WGPUQuerySet query_set = wgpuDeviceCreateQuerySet(gpu.device, &query_desc);
        const std::uint64_t bytes = 2 * sizeof(std::uint64_t);
        WGPUBufferDescriptor resolve_desc{};
        resolve_desc.label = sv("timestamp-resolve");
        resolve_desc.size = bytes;
        resolve_desc.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_QueryResolve | WGPUBufferUsage_MapRead;
        WGPUBuffer resolve = wgpuDeviceCreateBuffer(gpu.device, &resolve_desc);
        if (query_set == nullptr || resolve == nullptr) {
            check(false, "create timestamp query set + resolve buffer");
        } else {
            WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(gpu.device, nullptr);
            wgpuCommandEncoderWriteTimestamp(encoder, query_set, 0);
            wgpuCommandEncoderWriteTimestamp(encoder, query_set, 1);
            wgpuCommandEncoderResolveQuerySet(encoder, query_set, 0, 2, resolve, 0);
            WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
            wgpuQueueSubmit(gpu.queue, 1, &commands);
            wgpuCommandBufferRelease(commands);
            wgpuCommandEncoderRelease(encoder);
            MapRequest mapped;
            WGPUBufferMapCallbackInfo map_info{};
            map_info.mode = WGPUCallbackMode_WaitAnyOnly;
            map_info.callback = &on_mapped;
            map_info.userdata1 = &mapped;
            const WGPUFuture map_future = wgpuBufferMapAsync(resolve, WGPUMapMode_Read, 0, bytes, map_info);
            wait_future(gpu.instance, map_future);
            if (mapped.status == WGPUMapAsyncStatus_Success) {
                const auto* stamps = static_cast<const std::uint64_t*>(wgpuBufferGetConstMappedRange(resolve, 0, bytes));
                if (stamps != nullptr) {
                    std::printf(
                        "timestamp query: raw ticks begin=%llu end=%llu delta=%llu\n"
                        "timestamp units: raw device ticks; the pinned C API exposes no timestamp-period "
                        "entry point at this revision, so no nanosecond conversion is claimed.\n",
                        static_cast<unsigned long long>(stamps[0]),
                        static_cast<unsigned long long>(stamps[1]),
                        static_cast<unsigned long long>(stamps[1] - stamps[0]));
                }
            } else {
                std::printf("timestamp query: resolve buffer map failed (%d)\n", static_cast<int>(mapped.status));
            }
            wgpuBufferUnmap(resolve);
        }
        if (resolve != nullptr) wgpuBufferRelease(resolve);
        if (query_set != nullptr) wgpuQuerySetRelease(query_set);
    } else {
        std::printf(
            "timestamp query: unavailable on this adapter (feature absent); no GPU timing "
            "period invented.\n");
    }

    tick(gpu.instance);
    std::printf("dawn_vulkan_probe: %d failed step(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
