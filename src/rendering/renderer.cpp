// Port of the GPU side of gpu/mod.rs on Dawn. See renderer.hpp.

#include "rendering/renderer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>

#include "rendering/shader_sources.hpp"

namespace fluido {

namespace {

constexpr WGPUTextureFormat SCENE_FORMAT = WGPUTextureFormat_RGB10A2Unorm;
/// Format of the half resolution target. It needs a real alpha channel.
constexpr WGPUTextureFormat HALF_FORMAT = WGPUTextureFormat_RGBA16Float;

WGPUStringView sv(const char* s) {
    return WGPUStringView{s, WGPU_STRLEN};
}

/// Globals the shape and glass shaders read.
struct GlobalsPadded {
    std::array<float, 2> size;
    std::array<float, 2> tex_size;
    std::array<float, 2> light;
    float time;
    float ppp;
    /// The quality step: 0 full, 1 reduced, 2 low.
    float quality;
    std::array<float, 3> pad;
};
static_assert(sizeof(GlobalsPadded) == 48);

/// Stats info of one pass.
struct StatInfo {
    std::array<float, 2> tex_size;
    std::array<float, 2> size;
    std::uint32_t first;
    std::array<std::uint32_t, 3> pad;
};
static_assert(sizeof(StatInfo) == 32);

/// Blocks until `future` completes. Needs the TimedWaitAny instance feature.
void wait_future(WGPUInstance instance, WGPUFuture future) {
    WGPUFutureWaitInfo info{};
    info.future = future;
    for (;;) {
        const WGPUWaitStatus s = wgpuInstanceWaitAny(instance, 1, &info, 1000'000'000ull);
        if (s == WGPUWaitStatus_TimedOut) {
            continue;
        }
        break;
    }
}

/// Pumps the instance once without blocking, so finished work calls back.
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
};

void on_device(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView, void* userdata1, void*) {
    auto* out = static_cast<DeviceRequest*>(userdata1);
    out->status = status;
    out->device = device;
}

void on_mapped(WGPUMapAsyncStatus status, WGPUStringView, void* userdata1, void*) {
    auto* state = static_cast<std::uint8_t*>(userdata1);
    *state = status == WGPUMapAsyncStatus_Success ? 2 : 3;
}

/// Premultiplied alpha blending.
constexpr WGPUBlendState PREMULTIPLIED = {
    WGPUBlendComponent{WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha},
    WGPUBlendComponent{WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_OneMinusSrcAlpha}};

}  // namespace

Gpu::~Gpu() {
    release();
}

Gpu::Gpu(Gpu&& other) noexcept
    : instance(other.instance),
      adapter(other.adapter),
      device(other.device),
      queue(other.queue) {
    other.instance = nullptr;
    other.adapter = nullptr;
    other.device = nullptr;
    other.queue = nullptr;
}

Gpu& Gpu::operator=(Gpu&& other) noexcept {
    if (this != &other) {
        release();
        instance = other.instance;
        adapter = other.adapter;
        device = other.device;
        queue = other.queue;
        other.instance = nullptr;
        other.adapter = nullptr;
        other.device = nullptr;
        other.queue = nullptr;
    }
    return *this;
}

void Gpu::release() {
    if (queue != nullptr) {
        wgpuQueueRelease(queue);
    }
    if (device != nullptr) {
        wgpuDeviceRelease(device);
    }
    if (adapter != nullptr) {
        wgpuAdapterRelease(adapter);
    }
    if (instance != nullptr) {
        wgpuInstanceRelease(instance);
    }
    queue = nullptr;
    device = nullptr;
    adapter = nullptr;
    instance = nullptr;
}

Gpu Gpu::make_instance() {
    // TimedWaitAny is what stands in for the reference's pollster: it lets a
    // thread block on one future.
    const WGPUInstanceFeatureName timed = WGPUInstanceFeatureName_TimedWaitAny;
    WGPUInstanceDescriptor desc{};
    desc.requiredFeatureCount = 1;
    desc.requiredFeatures = &timed;
    Gpu gpu;
    gpu.instance = wgpuCreateInstance(&desc);
    return gpu;
}

std::expected<void, std::string> Gpu::request_device(WGPUSurface surface, bool low_power) {
    if (instance == nullptr) {
        return std::unexpected(std::string("no instance"));
    }
    WGPURequestAdapterOptions options{};
    options.powerPreference =
        low_power ? WGPUPowerPreference_LowPower : WGPUPowerPreference_HighPerformance;
    options.compatibleSurface = surface;
    AdapterRequest request;
    WGPURequestAdapterCallbackInfo info{};
    info.mode = WGPUCallbackMode_WaitAnyOnly;
    info.callback = &on_adapter;
    info.userdata1 = &request;
    WGPUFuture future = wgpuInstanceRequestAdapter(instance, &options, info);
    wait_future(instance, future);
    if (request.status != WGPURequestAdapterStatus_Success || request.adapter == nullptr) {
        return std::unexpected(std::string("no graphics adapter"));
    }
    adapter = request.adapter;

    const bool timestamps = wgpuAdapterHasFeature(adapter, WGPUFeatureName_TimestampQuery);
    WGPULimits limits{};
    wgpuAdapterGetLimits(adapter, &limits);
    WGPUDeviceDescriptor device_desc{};
    device_desc.label = sv("fluido");
    if (timestamps) {
        const WGPUFeatureName feature = WGPUFeatureName_TimestampQuery;
        device_desc.requiredFeatureCount = 1;
        device_desc.requiredFeatures = &feature;
    }
    device_desc.requiredLimits = &limits;
    DeviceRequest device_request;
    WGPURequestDeviceCallbackInfo device_info{};
    device_info.mode = WGPUCallbackMode_WaitAnyOnly;
    device_info.callback = &on_device;
    device_info.userdata1 = &device_request;
    WGPUFuture device_future = wgpuAdapterRequestDevice(adapter, &device_desc, device_info);
    wait_future(instance, device_future);
    if (device_request.status != WGPURequestDeviceStatus_Success
        || device_request.device == nullptr) {
        return std::unexpected(std::string("no graphics device"));
    }
    device = device_request.device;
    queue = wgpuDeviceGetQueue(device);
    return {};
}

std::string Gpu::describe() const {
    if (adapter == nullptr) {
        return "no adapter";
    }
    WGPUAdapterInfo info{};
    wgpuAdapterGetInfo(adapter, &info);
    std::string out(info.vendor.data != nullptr ? info.vendor.data : "");
    out += " ";
    out += info.architecture.data != nullptr ? info.architecture.data : "";
    out += " (";
    out += std::to_string(static_cast<int>(info.backendType));
    out += ")";
    wgpuAdapterInfoFreeMembers(info);
    return out;
}

bool Renderer::Growable::write(
    WGPUDevice device, WGPUQueue queue, const void* data, std::size_t bytes) {
    if (bytes == 0) {
        return false;
    }
    const bool grown = bytes > wgpuBufferGetSize(buffer);
    if (grown) {
        if (buffer != nullptr) {
            wgpuBufferRelease(buffer);
        }
        std::uint64_t size = 1;
        while (size < bytes) {
            size <<= 1;
        }
        WGPUBufferDescriptor desc{};
        desc.label = sv(label);
        desc.size = size;
        desc.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
        buffer = wgpuDeviceCreateBuffer(device, &desc);
    }
    wgpuQueueWriteBuffer(queue, buffer, 0, data, bytes);
    return grown;
}

Renderer::Renderer(const Gpu& gpu, WGPUTextureFormat output_format)
    : device_(gpu.device),
      queue_(gpu.queue),
      instance_(gpu.instance),
      atlas_size_(0) {
    const std::string common = std::string(rendering::common_wgsl) + "\n";
    const auto module = [&](const char* label, const std::string& src) {
        WGPUShaderSourceWGSL wgsl{};
        wgsl.chain.sType = WGPUSType_ShaderSourceWGSL;
        wgsl.code = WGPUStringView{src.data(), src.size()};
        WGPUShaderModuleDescriptor desc{};
        desc.label = sv(label);
        desc.nextInChain = &wgsl.chain;
        return wgpuDeviceCreateShaderModule(device_, &desc);
    };
    WGPUShaderModule shape_mod = module("shape", common + rendering::shape_wgsl);
    WGPUShaderModule glass_mod = module("glass", common + rendering::glass_wgsl);
    WGPUShaderModule blur_mod = module("blur", rendering::blur_wgsl);
    WGPUShaderModule stats_mod = module("stats", rendering::stats_wgsl);

    const auto uniform = [&](std::uint32_t binding, WGPUShaderStage vis, bool dynamic) {
        WGPUBindGroupLayoutEntry e{};
        e.binding = binding;
        e.visibility = vis;
        e.buffer.type = WGPUBufferBindingType_Uniform;
        e.buffer.hasDynamicOffset = dynamic;
        return e;
    };
    const auto storage = [&](std::uint32_t binding, WGPUShaderStage vis, bool read_only) {
        WGPUBindGroupLayoutEntry e{};
        e.binding = binding;
        e.visibility = vis;
        e.buffer.type =
            read_only ? WGPUBufferBindingType_ReadOnlyStorage : WGPUBufferBindingType_Storage;
        return e;
    };
    const auto texture = [&](std::uint32_t binding, WGPUShaderStage vis) {
        WGPUBindGroupLayoutEntry e{};
        e.binding = binding;
        e.visibility = vis;
        e.texture.sampleType = WGPUTextureSampleType_Float;
        e.texture.viewDimension = WGPUTextureViewDimension_2D;
        return e;
    };
    const auto sampler_entry = [&](std::uint32_t binding, WGPUShaderStage vis) {
        WGPUBindGroupLayoutEntry e{};
        e.binding = binding;
        e.visibility = vis;
        e.sampler.type = WGPUSamplerBindingType_Filtering;
        return e;
    };

    {
        const WGPUBindGroupLayoutEntry entries[] = {
            uniform(0, WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, false),
            storage(1, WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, true),
            sampler_entry(2, WGPUShaderStage_Fragment),
            storage(3, WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, true)};
        shape_layout_ = make_layout("shape", entries, 4);
    }
    {
        const WGPUBindGroupLayoutEntry entries[] = {
            uniform(0, WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, false),
            storage(1, WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, true),
            sampler_entry(2, WGPUShaderStage_Fragment),
            storage(3, WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, true),
            storage(4, WGPUShaderStage_Vertex | WGPUShaderStage_Fragment, true)};
        glass_layout_ = make_layout("glass", entries, 5);
    }
    {
        const WGPUBindGroupLayoutEntry entries[] = {texture(0, WGPUShaderStage_Fragment),
                                                    texture(1, WGPUShaderStage_Fragment)};
        atlas_layout_ = make_layout("atlas", entries, 2);
    }
    {
        const WGPUBindGroupLayoutEntry entries[] = {texture(0, WGPUShaderStage_Fragment)};
        image_layout_ = make_layout("image", entries, 1);
    }
    {
        const WGPUBindGroupLayoutEntry entries[] = {texture(0, WGPUShaderStage_Fragment)};
        backdrop_layout_ = make_layout("backdrop", entries, 1);
    }
    {
        const WGPUBindGroupLayoutEntry entries[] = {texture(0, WGPUShaderStage_Fragment),
                                                    sampler_entry(1, WGPUShaderStage_Fragment)};
        blur_layout_ = make_layout("blur", entries, 2);
    }
    {
        const WGPUBindGroupLayoutEntry entries[] = {
            storage(0, WGPUShaderStage_Compute, true),
            storage(1, WGPUShaderStage_Compute, false),
            texture(2, WGPUShaderStage_Compute),
            sampler_entry(3, WGPUShaderStage_Compute),
            uniform(4, WGPUShaderStage_Compute, true)};
        stats_layout_ = make_layout("stats", entries, 5);
    }

    const auto pipe_layout = [&](const WGPUBindGroupLayout* groups, std::size_t count) {
        WGPUPipelineLayoutDescriptor desc{};
        desc.bindGroupLayoutCount = count;
        desc.bindGroupLayouts = groups;
        return wgpuDeviceCreatePipelineLayout(device_, &desc);
    };

    const WGPUBindGroupLayout shape_groups[] = {shape_layout_, atlas_layout_, image_layout_};
    WGPUPipelineLayout shape_pl = pipe_layout(shape_groups, 3);
    shape_pipe_ = make_pipe(
        "shape", shape_pl, shape_mod, "vs", "fs", WGPUPrimitiveTopology_TriangleStrip,
        SCENE_FORMAT, &PREMULTIPLIED, WGPUColorWriteMask_Red | WGPUColorWriteMask_Green | WGPUColorWriteMask_Blue);

    const WGPUBindGroupLayout glass_groups[] = {glass_layout_, backdrop_layout_};
    WGPUPipelineLayout glass_pl = pipe_layout(glass_groups, 2);
    glass_pipe_ = make_pipe(
        "glass", glass_pl, glass_mod, "vs", "fs", WGPUPrimitiveTopology_TriangleStrip,
        SCENE_FORMAT, &PREMULTIPLIED, WGPUColorWriteMask_Red | WGPUColorWriteMask_Green | WGPUColorWriteMask_Blue);
    half_pipe_ = make_pipe(
        "glass half", glass_pl, glass_mod, "vs_half", "fs_half",
        WGPUPrimitiveTopology_TriangleStrip, HALF_FORMAT, nullptr, WGPUColorWriteMask_All);

    WGPUPipelineLayout blur_pl = pipe_layout(&blur_layout_, 1);
    blur_pipe_ = make_pipe(
        "blur", blur_pl, blur_mod, "vs", "fs", WGPUPrimitiveTopology_TriangleList,
        SCENE_FORMAT, nullptr, 0);
    present_pipe_ = make_pipe(
        "present", blur_pl, blur_mod, "vs", "present", WGPUPrimitiveTopology_TriangleList,
        output_format, nullptr, 0);
    {
        WGPUComputePipelineDescriptor desc{};
        desc.label = sv("stats");
        desc.layout = pipe_layout(&stats_layout_, 1);
        desc.compute.module = stats_mod;
        desc.compute.entryPoint = sv("main");
        stats_pipe_ = wgpuDeviceCreateComputePipeline(device_, &desc);
    }

    {
        WGPUSamplerDescriptor desc{};
        desc.label = sv("linear");
        desc.magFilter = WGPUFilterMode_Linear;
        desc.minFilter = WGPUFilterMode_Linear;
        desc.mipmapFilter = WGPUMipmapFilterMode_Linear;
        sampler_ = wgpuDeviceCreateSampler(device_, &desc);
    }

    const auto buffer = [&](const char* label, std::uint64_t size, WGPUBufferUsage usage) {
        WGPUBufferDescriptor desc{};
        desc.label = sv(label);
        desc.size = size;
        desc.usage = usage;
        return wgpuDeviceCreateBuffer(device_, &desc);
    };
    globals_ = buffer("globals", sizeof(GlobalsPadded), WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
    shapes_ = Growable{buffer("shapes", 2048 * sizeof(ShapeInst), WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst), "shapes"};
    glasses_ = Growable{buffer("glasses", 128 * sizeof(GlassInst), WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst), "glasses"};
    gshapes_ = Growable{buffer("gshapes", 256 * sizeof(GShapeInst), WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst), "gshapes"};
    masks_ = Growable{buffer("masks", 64 * sizeof(MaskInst), WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst), "masks"};
    const Growable* shape_rest[] = {&shapes_};
    probes_ = buffer("probes", gpu::MAX_PROBES * 16, WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst);
    stats_ = buffer("stats", gpu::MAX_PROBES * 8, WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc);
    infos_ = buffer(
        "infos", gpu::MAX_PASSES * gpu::INFO_STRIDE, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);

    const auto tex2d = [&](const char* label, std::uint32_t size, WGPUTextureFormat format) {
        WGPUTextureDescriptor desc{};
        desc.label = sv(label);
        desc.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst
                   | WGPUTextureUsage_CopySrc;
        desc.size = {size, size, 1};
        desc.format = format;
        return wgpuDeviceCreateTexture(device_, &desc);
    };
    // The text engine starts with this atlas size.
    atlas_ = tex2d("glyphs", ATLAS_SIZE, WGPUTextureFormat_R8Unorm);
    atlas_size_ = ATLAS_SIZE;
    sprites_ = tex2d("sprites", SPRITE_ATLAS_SIZE, WGPUTextureFormat_RGBA8Unorm);
    atlas_group_ = atlas_group(atlas_layout_, atlas_, sprites_);

    shape_group_ = group4(shape_layout_, globals_, masks_, &sampler_, shape_rest, 1);
    {
        const Growable* glass_rest[] = {&glasses_, &gshapes_};
        glass_group_ = group4(glass_layout_, globals_, masks_, &sampler_, glass_rest, 2);
    }

    for (Readback& r : readbacks_) {
        r.buffer =
            buffer("stats readback", gpu::MAX_PROBES * 8, WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead);
    }

    if (wgpuDeviceHasFeature(device_, WGPUFeatureName_TimestampQuery)) {
        Timing t;
        WGPUQuerySetDescriptor set_desc{};
        set_desc.label = sv("timing");
        set_desc.type = WGPUQueryType_Timestamp;
        set_desc.count = 2;
        t.set = wgpuDeviceCreateQuerySet(device_, &set_desc);
        t.resolve = buffer("timing", 16, WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc);
        t.read = buffer("timing read", 16, WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead);
        t.period = gpu.timestamp_period();
        timing_ = t;
    }

    const char* full = std::getenv("FLUIDO_FULL_REDRAW");
    full_redraw_ = full != nullptr && std::string_view(full) != "0";
    const char* no_half = std::getenv("FLUIDO_NO_HALF");
    half_ = !(no_half != nullptr && std::string_view(no_half) != "0");

    const std::uint8_t white[4] = {255, 255, 255, 255};
    add_image(1, 1, white);
}

Renderer::~Renderer() {
    if (shape_pipe_ != nullptr) wgpuRenderPipelineRelease(shape_pipe_);
    if (glass_pipe_ != nullptr) wgpuRenderPipelineRelease(glass_pipe_);
    if (half_pipe_ != nullptr) wgpuRenderPipelineRelease(half_pipe_);
    if (blur_pipe_ != nullptr) wgpuRenderPipelineRelease(blur_pipe_);
    if (present_pipe_ != nullptr) wgpuRenderPipelineRelease(present_pipe_);
    if (stats_pipe_ != nullptr) wgpuComputePipelineRelease(stats_pipe_);
    if (shape_layout_ != nullptr) wgpuBindGroupLayoutRelease(shape_layout_);
    if (glass_layout_ != nullptr) wgpuBindGroupLayoutRelease(glass_layout_);
    if (backdrop_layout_ != nullptr) wgpuBindGroupLayoutRelease(backdrop_layout_);
    if (blur_layout_ != nullptr) wgpuBindGroupLayoutRelease(blur_layout_);
    if (image_layout_ != nullptr) wgpuBindGroupLayoutRelease(image_layout_);
    if (stats_layout_ != nullptr) wgpuBindGroupLayoutRelease(stats_layout_);
    if (atlas_layout_ != nullptr) wgpuBindGroupLayoutRelease(atlas_layout_);
    if (sampler_ != nullptr) wgpuSamplerRelease(sampler_);
    if (globals_ != nullptr) wgpuBufferRelease(globals_);
    if (shapes_.buffer != nullptr) wgpuBufferRelease(shapes_.buffer);
    if (glasses_.buffer != nullptr) wgpuBufferRelease(glasses_.buffer);
    if (gshapes_.buffer != nullptr) wgpuBufferRelease(gshapes_.buffer);
    if (masks_.buffer != nullptr) wgpuBufferRelease(masks_.buffer);
    if (shape_group_ != nullptr) wgpuBindGroupRelease(shape_group_);
    if (glass_group_ != nullptr) wgpuBindGroupRelease(glass_group_);
    if (atlas_ != nullptr) wgpuTextureRelease(atlas_);
    if (sprites_ != nullptr) wgpuTextureRelease(sprites_);
    if (atlas_group_ != nullptr) wgpuBindGroupRelease(atlas_group_);
    for (auto& [id, entry] : images_) {
        wgpuTextureRelease(entry.texture);
        wgpuBindGroupRelease(entry.group);
    }
    if (probes_ != nullptr) wgpuBufferRelease(probes_);
    if (stats_ != nullptr) wgpuBufferRelease(stats_);
    if (infos_ != nullptr) wgpuBufferRelease(infos_);
    for (Readback& r : readbacks_) {
        if (r.buffer != nullptr) wgpuBufferRelease(r.buffer);
    }
    if (targets_) {
        if (targets_->scene != nullptr) wgpuTextureRelease(targets_->scene);
        if (targets_->scene_view != nullptr) wgpuTextureViewRelease(targets_->scene_view);
        if (targets_->present_group != nullptr) wgpuBindGroupRelease(targets_->present_group);
        if (targets_->half != nullptr) wgpuTextureRelease(targets_->half);
        if (targets_->half_view != nullptr) wgpuTextureViewRelease(targets_->half_view);
        if (targets_->half_group != nullptr) wgpuBindGroupRelease(targets_->half_group);
        for (auto& level : targets_->levels) {
            if (level) {
                if (level->backdrop != nullptr) wgpuTextureRelease(level->backdrop);
                for (WGPUTextureView v : level->mip_views) wgpuTextureViewRelease(v);
                for (WGPUBindGroup g : level->mip_groups) wgpuBindGroupRelease(g);
                if (level->glass_group != nullptr) wgpuBindGroupRelease(level->glass_group);
                if (level->stats_group != nullptr) wgpuBindGroupRelease(level->stats_group);
            }
        }
    }
    if (timing_) {
        if (timing_->set != nullptr) wgpuQuerySetRelease(timing_->set);
        if (timing_->resolve != nullptr) wgpuBufferRelease(timing_->resolve);
        if (timing_->read != nullptr) wgpuBufferRelease(timing_->read);
    }
}

WGPUBindGroupLayout Renderer::make_layout(
    const char* label, const WGPUBindGroupLayoutEntry* entries, std::size_t count) {
    WGPUBindGroupLayoutDescriptor desc{};
    desc.label = sv(label);
    desc.entryCount = count;
    desc.entries = entries;
    return wgpuDeviceCreateBindGroupLayout(device_, &desc);
}

WGPURenderPipeline Renderer::make_pipe(
    const char* label, WGPUPipelineLayout layout, WGPUShaderModule module,
    const char* vs, const char* fs, WGPUPrimitiveTopology topo,
    WGPUTextureFormat format, const WGPUBlendState* blend, WGPUColorWriteMask write_mask) {
    WGPURenderPipelineDescriptor desc{};
    desc.label = sv(label);
    desc.layout = layout;
    desc.vertex.module = module;
    desc.vertex.entryPoint = sv(vs);
    desc.primitive.topology = topo;
    desc.primitive.frontFace = WGPUFrontFace_CCW;
    desc.multisample.count = 1;
    desc.multisample.mask = 0xFFFFFFFFu;
    WGPUColorTargetState target{};
    target.format = format;
    target.blend = blend;
    target.writeMask = write_mask;
    WGPUFragmentState fragment{};
    fragment.module = module;
    fragment.entryPoint = sv(fs);
    fragment.targetCount = 1;
    fragment.targets = &target;
    desc.fragment = &fragment;
    return wgpuDeviceCreateRenderPipeline(device_, &desc);
}

WGPUBindGroup Renderer::group4(
    WGPUBindGroupLayout layout, WGPUBuffer globals, const Growable& masks,
    const WGPUSampler* sampler, const Growable* const* rest, std::size_t rest_count) {
    WGPUBindGroupEntry entries[5];
    std::size_t n = 0;
    entries[n++] = WGPUBindGroupEntry{nullptr, 0, globals, 0, WGPU_WHOLE_SIZE, nullptr, nullptr};
    entries[n++] = WGPUBindGroupEntry{nullptr, 1, masks.buffer, 0, WGPU_WHOLE_SIZE, nullptr, nullptr};
    if (sampler != nullptr) {
        entries[n++] = WGPUBindGroupEntry{nullptr, 2, nullptr, 0, 0, *sampler, nullptr};
    }
    for (std::size_t i = 0; i < rest_count; ++i) {
        entries[n++] = WGPUBindGroupEntry{
            nullptr, static_cast<std::uint32_t>(3 + i), rest[i]->buffer, 0, WGPU_WHOLE_SIZE,
            nullptr, nullptr};
    }
    WGPUBindGroupDescriptor desc{};
    desc.layout = layout;
    desc.entryCount = n;
    desc.entries = entries;
    return wgpuDeviceCreateBindGroup(device_, &desc);
}

WGPUBindGroup Renderer::atlas_group(
    WGPUBindGroupLayout layout, WGPUTexture atlas, WGPUTexture sprites) {
    const WGPUBindGroupEntry entries[] = {
        WGPUBindGroupEntry{nullptr, 0, nullptr, 0, 0, nullptr, wgpuTextureCreateView(atlas, nullptr)},
        WGPUBindGroupEntry{nullptr, 1, nullptr, 0, 0, nullptr, wgpuTextureCreateView(sprites, nullptr)},
    };
    WGPUBindGroupDescriptor desc{};
    desc.label = sv("atlas");
    desc.layout = layout;
    desc.entryCount = 2;
    desc.entries = entries;
    WGPUBindGroup group = wgpuDeviceCreateBindGroup(device_, &desc);
    wgpuTextureViewRelease(entries[0].textureView);
    wgpuTextureViewRelease(entries[1].textureView);
    return group;
}

ImageId Renderer::add_image(std::uint32_t w, std::uint32_t h, const std::uint8_t* rgba) {
    const std::uint32_t levels =
        32 - static_cast<std::uint32_t>(__builtin_clz(std::max(std::max(w, h), 1u)));
    WGPUTextureDescriptor desc{};
    desc.label = sv("image");
    desc.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
    desc.size = {w, h, 1};
    desc.mipLevelCount = levels;
    desc.format = WGPUTextureFormat_RGBA8Unorm;
    WGPUTexture t = wgpuDeviceCreateTexture(device_, &desc);
    write_texture(t, 0, 0, 0, w, h, 4, rgba);
    // Smaller versions, so scaled down images stay smooth.
    std::uint32_t lw = w;
    std::uint32_t lh = h;
    std::vector<std::uint8_t> level;
    for (std::uint32_t m = 1; m < levels; ++m) {
        const std::uint8_t* src = m == 1 ? rgba : level.data();
        const auto [nw, nh, next] = gpu::halve(src, lw, lh);
        write_texture(t, m, 0, 0, nw, nh, 4, next.data());
        lw = nw;
        lh = nh;
        level = std::move(next);
    }
    WGPUBindGroupEntry entry{};
    entry.binding = 0;
    entry.textureView = wgpuTextureCreateView(t, nullptr);
    WGPUBindGroupDescriptor group_desc{};
    group_desc.label = sv("image");
    group_desc.layout = image_layout_;
    group_desc.entryCount = 1;
    group_desc.entries = &entry;
    WGPUBindGroup group = wgpuDeviceCreateBindGroup(device_, &group_desc);
    wgpuTextureViewRelease(entry.textureView);
    const std::uint32_t id = next_image_++;
    images_[id] = ImageEntry{t, group};
    return ImageId(id);
}

void Renderer::remove_image(ImageId id) {
    if (id.value == 0) {
        return;
    }
    const auto it = images_.find(id.value);
    if (it == images_.end()) {
        return;
    }
    wgpuTextureRelease(it->second.texture);
    wgpuBindGroupRelease(it->second.group);
    images_.erase(it);
}

void Renderer::write_texture(
    WGPUTexture t, std::uint32_t mip, std::uint32_t x, std::uint32_t y,
    std::uint32_t w, std::uint32_t h, std::uint32_t bpp, const void* data) {
    WGPUTexelCopyTextureInfo dest{};
    dest.texture = t;
    dest.mipLevel = mip;
    dest.origin = {x, y, 0};
    dest.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferLayout layout{};
    layout.bytesPerRow = w * bpp;
    layout.rowsPerImage = h;
    const WGPUExtent3D size{w, h, 1};
    wgpuQueueWriteTexture(
        queue_, &dest, data, static_cast<std::size_t>(w) * h * bpp, &layout, &size);
}

void Renderer::upload_atlas(TextEngine& text) {
    if (text.take_atlas_reset()) {
        damage_.valid = false;
    }
    if (text.atlas_size() != atlas_size_) {
        grow_atlas(text.atlas_size());
    }
    std::vector<AtlasUpload> uploads = std::move(text.uploads());
    for (AtlasUpload& u : uploads) {
        WGPUTexture t = u.color ? sprites_ : atlas_;
        const std::uint32_t bpp = u.color ? 4 : 1;
        std::vector<std::uint8_t>& data = u.data;
        if (u.color) {
            // The sampler interpolates, so store premultiplied.
            for (std::size_t i = 0; i + 3 < data.size(); i += 4) {
                const unsigned a = data[i + 3];
                for (int c = 0; c < 3; ++c) {
                    data[i + c] = static_cast<std::uint8_t>(data[i + c] * a / 255);
                }
            }
        }
        write_texture(t, 0, u.x, u.y, u.w, u.h, bpp, data.data());
    }
}

void Renderer::grow_atlas(std::uint32_t size) {
    WGPUTextureDescriptor desc{};
    desc.label = sv("glyphs");
    desc.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst
               | WGPUTextureUsage_CopySrc;
    desc.size = {size, size, 1};
    desc.format = WGPUTextureFormat_R8Unorm;
    WGPUTexture atlas = wgpuDeviceCreateTexture(device_, &desc);
    const std::uint32_t old = std::min(atlas_size_, size);
    WGPUCommandEncoderDescriptor enc_desc{};
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_, &enc_desc);
    WGPUTexelCopyTextureInfo src_info{};
    src_info.texture = atlas_;
    WGPUTexelCopyTextureInfo dst_info{};
    dst_info.texture = atlas;
    const WGPUExtent3D copy_size{old, old, 1};
    wgpuCommandEncoderCopyTextureToTexture(enc, &src_info, &dst_info, &copy_size);
    WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(queue_, 1, &cmd);
    wgpuCommandEncoderRelease(enc);
    WGPUBindGroup group = atlas_group(atlas_layout_, atlas, sprites_);
    if (atlas_group_ != nullptr) {
        wgpuBindGroupRelease(atlas_group_);
    }
    atlas_group_ = group;
    if (atlas_ != nullptr) {
        wgpuTextureRelease(atlas_);
    }
    atlas_ = atlas;
    atlas_size_ = size;
}

void Renderer::ensure_targets(std::uint32_t w, std::uint32_t h) {
    if (targets_ && targets_->w == w && targets_->h == h) {
        return;
    }
    if (targets_) {
        wgpuTextureRelease(targets_->scene);
        wgpuTextureViewRelease(targets_->scene_view);
        wgpuBindGroupRelease(targets_->present_group);
        wgpuTextureRelease(targets_->half);
        wgpuTextureViewRelease(targets_->half_view);
        wgpuBindGroupRelease(targets_->half_group);
        for (auto& level : targets_->levels) {
            if (level) {
                wgpuTextureRelease(level->backdrop);
                for (WGPUTextureView v : level->mip_views) wgpuTextureViewRelease(v);
                for (WGPUBindGroup g : level->mip_groups) wgpuBindGroupRelease(g);
                if (level->glass_group != nullptr) wgpuBindGroupRelease(level->glass_group);
                if (level->stats_group != nullptr) wgpuBindGroupRelease(level->stats_group);
            }
        }
        targets_.reset();
    }
    const std::uint32_t tex_w = (w + gpu::PAD - 1) / gpu::PAD * gpu::PAD;
    const std::uint32_t tex_h = (h + gpu::PAD - 1) / gpu::PAD * gpu::PAD;
    Targets t;
    t.w = w;
    t.h = h;
    t.tex_w = tex_w;
    t.tex_h = tex_h;
    {
        WGPUTextureDescriptor desc{};
        desc.label = sv("scene");
        desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding
                   | WGPUTextureUsage_CopySrc;
        desc.size = {tex_w, tex_h, 1};
        desc.format = SCENE_FORMAT;
        t.scene = wgpuDeviceCreateTexture(device_, &desc);
    }
    t.scene_view = wgpuTextureCreateView(t.scene, nullptr);
    t.present_group = blur_group(t.scene_view);
    {
        WGPUTextureDescriptor desc{};
        desc.label = sv("half");
        desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
        desc.size = {tex_w / 2, tex_h / 2, 1};
        desc.format = HALF_FORMAT;
        t.half = wgpuDeviceCreateTexture(device_, &desc);
        t.half_view = wgpuTextureCreateView(t.half, nullptr);
    }
    t.half_group = nullptr;
    {
        WGPUBindGroupEntry entry{};
        entry.binding = 0;
        entry.textureView = t.half_view;
        WGPUBindGroupDescriptor desc{};
        desc.label = sv("half");
        desc.layout = image_layout_;
        desc.entryCount = 1;
        desc.entries = &entry;
        t.half_group = wgpuDeviceCreateBindGroup(device_, &desc);
    }
    // New textures hold nothing yet.
    damage_.valid = false;
    targets_ = std::move(t);
}

WGPUBindGroup Renderer::blur_group(WGPUTextureView view) {
    const WGPUBindGroupEntry entries[] = {
        WGPUBindGroupEntry{nullptr, 0, nullptr, 0, 0, nullptr, view},
        WGPUBindGroupEntry{nullptr, 1, nullptr, 0, 0, sampler_, nullptr},
    };
    WGPUBindGroupDescriptor desc{};
    desc.layout = blur_layout_;
    desc.entryCount = 2;
    desc.entries = entries;
    return wgpuDeviceCreateBindGroup(device_, &desc);
}

void Renderer::ensure_level(std::size_t pass) {
    if (!targets_) {
        return;
    }
    if (pass < targets_->levels.size() && targets_->levels[pass]) {
        return;
    }
    const std::uint32_t tex_w = targets_->tex_w;
    const std::uint32_t tex_h = targets_->tex_h;
    WGPUTextureDescriptor desc{};
    desc.label = sv("backdrop");
    desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding
               | WGPUTextureUsage_CopyDst;
    desc.size = {tex_w, tex_h, 1};
    desc.mipLevelCount = gpu::MIPS;
    desc.format = SCENE_FORMAT;
    WGPUTexture backdrop = wgpuDeviceCreateTexture(device_, &desc);
    WGPUTextureView full = wgpuTextureCreateView(backdrop, nullptr);
    std::vector<WGPUTextureView> mip_views;
    std::vector<WGPUBindGroup> mip_groups;
    for (std::uint32_t i = 0; i < gpu::MIPS; ++i) {
        WGPUTextureViewDescriptor view_desc{};
        view_desc.baseMipLevel = i;
        view_desc.mipLevelCount = 1;
        WGPUTextureView v = wgpuTextureCreateView(backdrop, &view_desc);
        mip_views.push_back(v);
        mip_groups.push_back(blur_group(v));
    }
    const WGPUBindGroupEntry glass_entries[] = {
        WGPUBindGroupEntry{nullptr, 0, nullptr, 0, 0, nullptr, full},
    };
    WGPUBindGroupDescriptor glass_desc{};
    glass_desc.label = sv("backdrop");
    glass_desc.layout = backdrop_layout_;
    glass_desc.entryCount = 1;
    glass_desc.entries = glass_entries;
    WGPUBindGroup glass_group = wgpuDeviceCreateBindGroup(device_, &glass_desc);

    const WGPUBindGroupEntry stats_entries[] = {
        WGPUBindGroupEntry{nullptr, 0, probes_, 0, WGPU_WHOLE_SIZE, nullptr, nullptr},
        WGPUBindGroupEntry{nullptr, 1, stats_, 0, WGPU_WHOLE_SIZE, nullptr, nullptr},
        WGPUBindGroupEntry{nullptr, 2, nullptr, 0, 0, nullptr, full},
        WGPUBindGroupEntry{nullptr, 3, nullptr, 0, 0, sampler_, nullptr},
        WGPUBindGroupEntry{nullptr, 4, infos_, 0, sizeof(StatInfo), nullptr, nullptr},
    };
    WGPUBindGroupDescriptor stats_desc{};
    stats_desc.label = sv("stats");
    stats_desc.layout = stats_layout_;
    stats_desc.entryCount = 5;
    stats_desc.entries = stats_entries;
    WGPUBindGroup stats_group = wgpuDeviceCreateBindGroup(device_, &stats_desc);

    Level level{backdrop, std::move(mip_views), std::move(mip_groups), glass_group, stats_group};
    while (targets_->levels.size() <= pass) {
        targets_->levels.emplace_back();
    }
    targets_->levels[pass] = std::move(level);
    // The new backdrop holds nothing: its glass must capture.
    damage_.valid = false;
}

void Renderer::set_full_redraw(bool on) {
    full_redraw_ = on;
}

void Renderer::set_half_resolution(bool on) {
    if (half_ != on) {
        half_ = on;
        damage_.valid = false;
    }
}

void Renderer::set_quality(Quality quality) {
    if (quality_ != quality) {
        if (gpu::quality_step(quality_) != gpu::quality_step(quality) || quality == Quality::Auto) {
            damage_.valid = false;
        }
        quality_ = quality;
        auto_ = gpu::AutoQuality{};
    }
}

std::uint32_t Renderer::quality_step() const {
    return quality_ == Quality::Auto ? auto_.step : gpu::quality_step(quality_);
}

bool Renderer::stats_pending() const {
    for (const Readback& r : readbacks_) {
        if (r.state != 0) {
            return true;
        }
    }
    if (timing_ && timing_->state != 0) {
        return true;
    }
    return false;
}

const std::vector<std::tuple<std::uint64_t, float, float>>& Renderer::poll_stats() {
    tick(instance_);
    stats_out_.clear();
    for (Readback& r : readbacks_) {
        if (r.state == 2) {
            const void* view = wgpuBufferGetConstMappedRange(r.buffer, 0, gpu::MAX_PROBES * 8);
            if (view != nullptr) {
                const auto* v = static_cast<const float*>(view);
                for (std::size_t i = 0; i < r.keys.size(); ++i) {
                    stats_out_.emplace_back(r.keys[i], v[i * 2], v[i * 2 + 1]);
                }
            }
            wgpuBufferUnmap(r.buffer);
            r.state = 0;
        } else if (r.state == 3) {
            r.state = 0;
        }
    }
    if (timing_ && timing_->state == 2) {
        const void* view = wgpuBufferGetConstMappedRange(timing_->read, 0, 16);
        if (view != nullptr) {
            const auto* v = static_cast<const std::uint64_t*>(view);
            const float ms =
                static_cast<float>(v[1] - v[0]) * timing_->period / 1e6f;
            std::optional<float> s = frame_stats.gpu_ms;
            frame_stats.gpu_ms = s ? *s * 0.9f + ms * 0.1f : ms;
            frame_stats.gpu_ms_last = ms;
            // A frame that redrew a small part says little about the rest.
            if (quality_ == Quality::Auto && timing_->large && auto_.feed(ms)) {
                damage_.valid = false;
            }
        }
        wgpuBufferUnmap(timing_->read);
        timing_->state = 0;
    }
    return stats_out_;
}

void Renderer::render(const DrawData& data, WGPUTextureView target, std::uint32_t w, std::uint32_t h) {
    set_quality(quality_ == Quality::Auto
                    ? Quality::Auto
                    : quality_);
    // The context stores the quality as a step; the renderer resolves Auto.
    switch (data.quality) {
        case 1: set_quality(Quality::Reduced); break;
        case 2: set_quality(Quality::Low); break;
        default: set_quality(Quality::Auto); break;
    }
    ensure_targets(w, h);
    const Targets& t = *targets_;
    const gpu::Px screen{0.0f, 0.0f, static_cast<float>(t.tex_w), static_cast<float>(t.tex_h)};
    gpu::plan_into(data, screen, grid_, plan_);
    // Backdrops for the passes with glass. A new one makes the frame full.
    for (std::size_t pi = 0; pi < plan_.passes.size(); ++pi) {
        if (!plan_.passes[pi].glass.empty()) {
            ensure_level(pi);
        }
    }
    if (full_redraw_) {
        damage_.valid = false;
    }
    const std::optional<gpu::Px> found = damage_.find(data, plan_, screen);
    const gpu::Px area = found ? *found : gpu::Px{0.0f, 0.0f, 0.0f, 0.0f};
    const std::vector<bool>& dirty = damage_.dirty;
    Scratch& sc = scratch_;
    const bool nothing = area.empty();
    const bool whole = !nothing && area.x0 <= 0.0f && area.y0 <= 0.0f
                    && area.x1 >= screen.x1 && area.y1 >= screen.y1;
    // A part of the window is cleared by a rectangle in the clear color,
    // drawn first in the first pass.
    std::optional<std::uint32_t> clear;
    if (!whole && !nothing) {
        const auto c = data.clear;
        const gpu::Px r = area.grow(4.0f);
        ShapeInst s{};
        s.rect = {r.x0, r.y0, r.x1, r.y1};
        s.color = {c[0], c[1], c[2], 1.0f};
        s.color2 = {c[0], c[1], c[2], 1.0f};
        s.clip = {r.x0, r.y0, r.x1, r.y1};
        s.power = 2.0f;
        plan_.shapes.push_back(s);
        clear = static_cast<std::uint32_t>(plan_.shapes.size()) - 1;
    }

    // The insides drawn at half resolution, each composited by a shape.
    glass_scratch_ = data.glasses;
    half_shapes_.assign(glass_scratch_.size(), 0xFFFFFFFFu);
    // Below full quality glass casts no shadow, so each element covers
    // only its body. On integrated GPUs glass costs by the pixels it
    // covers more than by its math.
    if (quality_step() >= 1) {
        for (GlassInst& g : glass_scratch_) {
            if (g.shadow > 0.0f) {
                const gpu::Px body = gpu::glass_body(data, g).grow(2.0f + g.fuse * 0.3f);
                const gpu::Px b = gpu::Px::make(g.bounds).intersect(body);
                g.bounds = {b.x0, b.y0, b.x1, b.y1};
                g.shadow = 0.0f;
            }
        }
    }
    for (const gpu::Pass& p : plan_.passes) {
        for (const gpu::GlassUse& u : p.glass) {
            GlassInst& g = glass_scratch_[u.index];
            const auto r = half_ ? gpu::interior(data, g, data.ppp) : std::nullopt;
            if (!r) {
                continue;
            }
            g.interior = {r->x0, r->y0, r->x1, r->y1};
            half_shapes_[u.index] = static_cast<std::uint32_t>(plan_.shapes.size());
            ShapeInst s{};
            s.rect = {r->x0, r->y0, r->x1, r->y1};
            s.uv = {r->x0 / screen.x1, r->y0 / screen.y1, r->x1 / screen.x1, r->y1 / screen.y1};
            s.color = {1.0f, 1.0f, 1.0f, 1.0f};
            s.color2 = {1.0f, 1.0f, 1.0f, 1.0f};
            s.clip = g.clip;
            s.kind = gpu::HALF_SHAPE;
            s.mask = g.mask;
            s.power = 2.0f;
            plan_.shapes.push_back(s);
        }
    }

    // What each pass captures: the reads of its glass that reads again,
    // with the measurements of that glass.
    sc.captures.clear();
    sc.capture_ranges.clear();
    sc.lods.clear();
    sc.probe_list.clear();
    sc.probe_ranges.clear();
    std::size_t gi = 0;
    for (const gpu::Pass& p : plan_.passes) {
        sc.caps.clear();
        std::uint32_t lod = 0;
        const std::uint32_t first = static_cast<std::uint32_t>(sc.probe_list.size());
        for (const gpu::GlassUse& u : p.glass) {
            const bool again = gi < dirty.size() && dirty[gi];
            ++gi;
            if (!again || nothing) {
                continue;
            }
            gpu::add_capture(
                sc.caps, gpu::Capture{u.reads.intersect(area), std::min(u.first, u.lod)});
            lod = std::max(lod, u.lod);
            if (u.probe != 0xFFFFFFFFu && sc.probe_list.size() < gpu::MAX_PROBES) {
                sc.probe_list.push_back(u.probe);
            }
        }
        const std::size_t start = sc.captures.size();
        for (const gpu::Capture& c : sc.caps) {
            sc.captures.push_back(c);
        }
        sc.capture_ranges.emplace_back(start, sc.captures.size());
        sc.lods.push_back(lod);
        sc.probe_ranges.emplace_back(first, static_cast<std::uint32_t>(sc.probe_list.size()));
    }

    const bool masks_new =
        masks_.write(device_, queue_, data.masks.data(), data.masks.size() * sizeof(MaskInst));
    if (shapes_.write(
            device_, queue_, plan_.shapes.data(), plan_.shapes.size() * sizeof(ShapeInst))
        || masks_new) {
        if (shape_group_ != nullptr) {
            wgpuBindGroupRelease(shape_group_);
        }
        const Growable* shape_rest[] = {&shapes_};
        shape_group_ = group4(shape_layout_, globals_, masks_, &sampler_, shape_rest, 1);
    }
    if (glasses_.write(
            device_, queue_, glass_scratch_.data(),
            glass_scratch_.size() * sizeof(GlassInst))
        || gshapes_.write(
               device_, queue_, data.gshapes.data(), data.gshapes.size() * sizeof(GShapeInst))
        || masks_new) {
        if (glass_group_ != nullptr) {
            wgpuBindGroupRelease(glass_group_);
        }
        const Growable* rest[] = {&glasses_, &gshapes_};
        glass_group_ = group4(glass_layout_, globals_, masks_, &sampler_, rest, 2);
    }
    {
        GlobalsPadded globals{};
        globals.size = {static_cast<float>(w), static_cast<float>(h)};
        globals.tex_size = {static_cast<float>(t.tex_w), static_cast<float>(t.tex_h)};
        globals.light = data.light;
        globals.time = data.time;
        globals.ppp = data.ppp;
        globals.quality = static_cast<float>(quality_step());
        wgpuQueueWriteBuffer(queue_, globals_, 0, &globals, sizeof(globals));
    }
    const std::size_t n_probes = sc.probe_list.size();
    if (n_probes > 0) {
        sc.rects.clear();
        for (const std::uint32_t p : sc.probe_list) {
            sc.rects.push_back(data.probes[p].second);
        }
        wgpuQueueWriteBuffer(
            queue_, probes_, 0, sc.rects.data(), sc.rects.size() * sizeof(float) * 4);
    }

    const std::size_t pass_count =
        nothing ? 0 : std::min(plan_.passes.size(), static_cast<std::size_t>(gpu::MAX_PASSES));
    sc.infos.clear();
    sc.infos.assign(pass_count * gpu::INFO_STRIDE, 0);
    for (std::size_t i = 0; i < pass_count; ++i) {
        StatInfo info{};
        info.tex_size = {static_cast<float>(t.tex_w), static_cast<float>(t.tex_h)};
        info.size = {static_cast<float>(w), static_cast<float>(h)};
        info.first = sc.probe_ranges[i].first;
        const std::size_t at = i * gpu::INFO_STRIDE;
        std::memcpy(sc.infos.data() + at, &info, sizeof(StatInfo));
    }
    if (!sc.infos.empty()) {
        wgpuQueueWriteBuffer(queue_, infos_, 0, sc.infos.data(), sc.infos.size());
    }

    WGPUCommandEncoderDescriptor enc_desc{};
    enc_desc.label = sv("frame");
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_, &enc_desc);
    const bool time_this = timing_ && timing_->state == 0;
    FrameStats fs{};
    fs.passes = static_cast<std::uint32_t>(pass_count);
    fs.shapes = nothing ? 0 : static_cast<std::uint32_t>(plan_.shapes.size());
    fs.glasses = static_cast<std::uint32_t>(data.glasses.size());
    fs.gpu_ms = frame_stats.gpu_ms;
    fs.gpu_ms_last = frame_stats.gpu_ms_last;
    fs.redrawn_px = nothing ? 0 : static_cast<std::uint64_t>(area.area());
    fs.quality = gpu::quality_from_step(quality_step());
    // Everything is drawn inside the changed area only.
    const auto scissor_x0 = std::min(
        static_cast<std::uint32_t>(std::max(area.x0, 0.0f)), t.tex_w);
    const auto scissor_y0 = std::min(
        static_cast<std::uint32_t>(std::max(area.y0, 0.0f)), t.tex_h);
    const auto scissor_x1 = std::min(
        static_cast<std::uint32_t>(std::ceil(std::max(area.x1, 0.0f))), t.tex_w);
    const auto scissor_y1 = std::min(
        static_cast<std::uint32_t>(std::ceil(std::max(area.y1, 0.0f))), t.tex_h);
    const std::uint32_t sw = std::max(scissor_x1 - scissor_x0, 1u);
    const std::uint32_t sh = std::max(scissor_y1 - scissor_y0, 1u);

    for (std::size_t pi = 0; pi < pass_count; ++pi) {
        const gpu::Pass& p = plan_.passes[pi];
        const Level* level =
            pi < t.levels.size() && t.levels[pi] ? &*t.levels[pi] : nullptr;
        sc.copied.clear();
        if (level != nullptr) {
            for (std::size_t ci = sc.capture_ranges[pi].first;
                 ci < sc.capture_ranges[pi].second; ++ci) {
                const gpu::Capture& cap = sc.captures[ci];
                const auto align = [&](float v) {
                    return static_cast<std::uint32_t>(std::max(v, 0.0f)) / gpu::PAD * gpu::PAD;
                };
                const std::uint32_t x0 = std::min(align(cap.rect.x0), t.tex_w);
                const std::uint32_t y0 = std::min(align(cap.rect.y0), t.tex_h);
                const std::uint32_t x1 = std::min(
                    (static_cast<std::uint32_t>(std::ceil(std::max(cap.rect.x1, 0.0f)))
                     + gpu::PAD - 1)
                        / gpu::PAD * gpu::PAD,
                    t.tex_w);
                const std::uint32_t y1 = std::min(
                    (static_cast<std::uint32_t>(std::ceil(std::max(cap.rect.y1, 0.0f)))
                     + gpu::PAD - 1)
                        / gpu::PAD * gpu::PAD,
                    t.tex_h);
                if (x1 > x0 && y1 > y0 && cap.first > 0) {
                    // Filtered from the scene in the first blur step.
                    fs.captured_px +=
                        (static_cast<std::uint64_t>(x1 - x0) * (y1 - y0)) >> (2 * cap.first);
                    sc.copied.push_back({x0, y0, x1, y1, cap.first});
                } else if (x1 > x0 && y1 > y0) {
                    fs.captured_px += static_cast<std::uint64_t>(x1 - x0) * (y1 - y0);
                    WGPUTexelCopyTextureInfo src_info{};
                    src_info.texture = t.scene;
                    src_info.origin = {x0, y0, 0};
                    src_info.aspect = WGPUTextureAspect_All;
                    WGPUTexelCopyTextureInfo dst_info{};
                    dst_info.texture = level->backdrop;
                    dst_info.origin = {x0, y0, 0};
                    dst_info.aspect = WGPUTextureAspect_All;
                    const WGPUExtent3D copy_size{x1 - x0, y1 - y0, 1};
                    wgpuCommandEncoderCopyTextureToTexture(enc, &src_info, &dst_info, &copy_size);
                    sc.copied.push_back({x0, y0, x1, y1, 0});
                }
            }
            if (!sc.copied.empty()) {
                for (std::uint32_t lod = 1; lod <= sc.lods[pi]; ++lod) {
                    WGPURenderPassColorAttachment color{};
                    color.view = level->mip_views[lod];
                    color.depthSlice = 0;
                    color.loadOp = WGPULoadOp_Load;
                    color.storeOp = WGPUStoreOp_Store;
                    WGPURenderPassDescriptor pass_desc{};
                    pass_desc.label = sv("blur");
                    pass_desc.colorAttachmentCount = 1;
                    pass_desc.colorAttachments = &color;
                    WGPURenderPassEncoder rp =
                        wgpuCommandEncoderBeginRenderPass(enc, &pass_desc);
                    wgpuRenderPassEncoderSetPipeline(rp, blur_pipe_);
                    bool from_scene = false;
                    bool have_scene_state = false;
                    for (const auto& [x0, y0, x1, y1, first] : sc.copied) {
                        // A capture without the full size copy reads the
                        // scene for its first level.
                        const bool scene = lod == 1 && first == 1;
                        if (!have_scene_state || from_scene != scene) {
                            from_scene = scene;
                            have_scene_state = true;
                            WGPUBindGroup src =
                                scene ? t.present_group : level->mip_groups[lod - 1];
                            wgpuRenderPassEncoderSetBindGroup(rp, 0, src, 0, nullptr);
                        }
                        wgpuRenderPassEncoderSetScissorRect(
                            rp, x0 >> lod, y0 >> lod, std::max((x1 - x0) >> lod, 1u),
                            std::max((y1 - y0) >> lod, 1u));
                        wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
                    }
                    wgpuRenderPassEncoderEnd(rp);
                    wgpuRenderPassEncoderRelease(rp);
                }
                const auto [probe_first, probe_last] = sc.probe_ranges[pi];
                if (probe_first != probe_last && pi < gpu::MAX_PASSES) {
                    WGPUComputePassDescriptor compute_desc{};
                    WGPUComputePassEncoder cp =
                        wgpuCommandEncoderBeginComputePass(enc, &compute_desc);
                    wgpuComputePassEncoderSetPipeline(cp, stats_pipe_);
                    const std::uint32_t offset =
                        static_cast<std::uint32_t>(pi * gpu::INFO_STRIDE);
                    wgpuComputePassEncoderSetBindGroup(cp, 0, level->stats_group, 1, &offset);
                    wgpuComputePassEncoderDispatchWorkgroups(cp, probe_last - probe_first, 1, 1);
                    wgpuComputePassEncoderEnd(cp);
                    wgpuComputePassEncoderRelease(cp);
                }
            }
        }
        // The insides of this pass at half resolution, inside the changed
        // area grown by the reach of the filter that scales them up.
        const bool halves =
            level != nullptr
            && std::any_of(
                   p.glass.begin(), p.glass.end(), [&](const gpu::GlassUse& u) {
                       return half_shapes_[u.index] != 0xFFFFFFFFu;
                   });
        if (halves) {
            const std::uint32_t hw = t.tex_w / 2;
            const std::uint32_t hh = t.tex_h / 2;
            const std::uint32_t x0 =
                std::min(static_cast<std::uint32_t>(std::max(area.x0 - 6.0f, 0.0f)) / 2, hw);
            const std::uint32_t y0 =
                std::min(static_cast<std::uint32_t>(std::max(area.y0 - 6.0f, 0.0f)) / 2, hh);
            const std::uint32_t x1 = std::min(
                (static_cast<std::uint32_t>(std::max(area.x1 + 6.0f, 0.0f)) + 1) / 2, hw);
            const std::uint32_t y1 = std::min(
                (static_cast<std::uint32_t>(std::max(area.y1 + 6.0f, 0.0f)) + 1) / 2, hh);
            if (x1 > x0 && y1 > y0) {
                WGPURenderPassColorAttachment color{};
                color.view = t.half_view;
                color.depthSlice = 0;
                color.loadOp = WGPULoadOp_Load;
                color.storeOp = WGPUStoreOp_Store;
                WGPURenderPassDescriptor pass_desc{};
                pass_desc.label = sv("half");
                pass_desc.colorAttachmentCount = 1;
                pass_desc.colorAttachments = &color;
                WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &pass_desc);
                wgpuRenderPassEncoderSetScissorRect(rp, x0, y0, x1 - x0, y1 - y0);
                wgpuRenderPassEncoderSetPipeline(rp, half_pipe_);
                wgpuRenderPassEncoderSetBindGroup(rp, 0, glass_group_, 0, nullptr);
                wgpuRenderPassEncoderSetBindGroup(rp, 1, level->glass_group, 0, nullptr);
                for (const gpu::GlassUse& u : p.glass) {
                    if (half_shapes_[u.index] != 0xFFFFFFFFu) {
                        wgpuRenderPassEncoderDraw(rp, 4, 1, 0, u.index);
                    }
                }
                wgpuRenderPassEncoderEnd(rp);
                wgpuRenderPassEncoderRelease(rp);
            }
        }
        WGPULoadOp load = WGPULoadOp_Load;
        if (pi == 0 && whole) {
            load = WGPULoadOp_Clear;
        }
        WGPURenderPassColorAttachment color{};
        color.view = t.scene_view;
        color.depthSlice = 0;
        color.loadOp = load;
        color.storeOp = WGPUStoreOp_Store;
        if (load == WGPULoadOp_Clear) {
            color.clearValue = {data.clear[0], data.clear[1], data.clear[2], 1.0};
        }
        WGPUPassTimestampWrites timestamp_writes{};
        bool timed_pass = false;
        if (time_this && pi == 0 && timing_) {
            timestamp_writes.querySet = timing_->set;
            timestamp_writes.beginningOfPassWriteIndex = 0;
            timestamp_writes.endOfPassWriteIndex = WGPU_QUERY_SET_INDEX_UNDEFINED;
            timed_pass = true;
        }
        WGPURenderPassDescriptor pass_desc{};
        pass_desc.label = sv("scene");
        pass_desc.colorAttachmentCount = 1;
        pass_desc.colorAttachments = &color;
        if (timed_pass) {
            pass_desc.timestampWrites = &timestamp_writes;
        }
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &pass_desc);
        wgpuRenderPassEncoderSetScissorRect(rp, scissor_x0, scissor_y0, sw, sh);
        std::uint32_t mode = 0;
        if (pi == 0 && clear) {
            const auto it = images_.find(0);
            if (it != images_.end()) {
                mode = 1;
                wgpuRenderPassEncoderSetPipeline(rp, shape_pipe_);
                wgpuRenderPassEncoderSetBindGroup(rp, 0, shape_group_, 0, nullptr);
                wgpuRenderPassEncoderSetBindGroup(rp, 1, atlas_group_, 0, nullptr);
                wgpuRenderPassEncoderSetBindGroup(rp, 2, it->second.group, 0, nullptr);
                wgpuRenderPassEncoderDraw(rp, 4, 1, 0, *clear);
            }
        }
        for (const gpu::Item& item : p.items) {
            if (const auto* run = std::get_if<gpu::Item::Shapes>(&item.data)) {
                if (mode != 1) {
                    mode = 1;
                    wgpuRenderPassEncoderSetPipeline(rp, shape_pipe_);
                    wgpuRenderPassEncoderSetBindGroup(rp, 0, shape_group_, 0, nullptr);
                    wgpuRenderPassEncoderSetBindGroup(rp, 1, atlas_group_, 0, nullptr);
                }
                auto it = images_.find(run->image.value);
                if (it == images_.end()) {
                    it = images_.find(0);
                }
                if (it != images_.end()) {
                    wgpuRenderPassEncoderSetBindGroup(rp, 2, it->second.group, 0, nullptr);
                    wgpuRenderPassEncoderDraw(
                        rp, 4, run->end - run->start, 0, run->start);
                }
            } else if (const auto* glass_item = std::get_if<gpu::Item::Glass>(&item.data)) {
                const std::uint32_t index = glass_item->index;
                if (index >= data.glasses.size() || level == nullptr) {
                    continue;
                }
                const GlassInst& g = data.glasses[index];
                const gpu::Px vis = gpu::Px::make(g.bounds)
                                        .intersect(gpu::Px::make(g.clip))
                                        .intersect(area);
                if (vis.empty()) {
                    continue;
                }
                const std::uint32_t half = half_shapes_[index];
                if (half != 0xFFFFFFFFu) {
                    if (mode != 1) {
                        mode = 1;
                        wgpuRenderPassEncoderSetPipeline(rp, shape_pipe_);
                        wgpuRenderPassEncoderSetBindGroup(rp, 0, shape_group_, 0, nullptr);
                        wgpuRenderPassEncoderSetBindGroup(rp, 1, atlas_group_, 0, nullptr);
                    }
                    wgpuRenderPassEncoderSetBindGroup(rp, 2, t.half_group, 0, nullptr);
                    wgpuRenderPassEncoderDraw(rp, 4, 1, 0, half);
                    mode = 1;
                }
                if (mode != 2) {
                    mode = 2;
                    wgpuRenderPassEncoderSetPipeline(rp, glass_pipe_);
                    wgpuRenderPassEncoderSetBindGroup(rp, 0, glass_group_, 0, nullptr);
                    wgpuRenderPassEncoderSetBindGroup(rp, 1, level->glass_group, 0, nullptr);
                }
                wgpuRenderPassEncoderDraw(rp, 10, 1, 0, index);
            }
        }
        wgpuRenderPassEncoderEnd(rp);
        wgpuRenderPassEncoderRelease(rp);
    }

    {
        WGPURenderPassColorAttachment color{};
        color.view = target;
        color.depthSlice = 0;
        color.loadOp = WGPULoadOp_Clear;
        color.clearValue = {0.0, 0.0, 0.0, 1.0};
        color.storeOp = WGPUStoreOp_Store;
        WGPUPassTimestampWrites timestamp_writes{};
        bool timed_present = false;
        if (time_this && timing_) {
            timestamp_writes.querySet = timing_->set;
            // Without scene passes the frame starts here.
            timestamp_writes.beginningOfPassWriteIndex =
                pass_count == 0 ? 0 : WGPU_QUERY_SET_INDEX_UNDEFINED;
            timestamp_writes.endOfPassWriteIndex = 1;
            timed_present = true;
        }
        WGPURenderPassDescriptor pass_desc{};
        pass_desc.label = sv("present");
        pass_desc.colorAttachmentCount = 1;
        pass_desc.colorAttachments = &color;
        if (timed_present) {
            pass_desc.timestampWrites = &timestamp_writes;
        }
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &pass_desc);
        wgpuRenderPassEncoderSetPipeline(rp, present_pipe_);
        wgpuRenderPassEncoderSetBindGroup(rp, 0, t.present_group, 0, nullptr);
        wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
        wgpuRenderPassEncoderEnd(rp);
        wgpuRenderPassEncoderRelease(rp);
    }

    if (time_this && timing_) {
        wgpuCommandEncoderResolveQuerySet(enc, timing_->set, 0, 2, timing_->resolve, 0);
        wgpuCommandEncoderCopyBufferToBuffer(enc, timing_->resolve, 0, timing_->read, 0, 16);
    }
    std::optional<std::size_t> slot;
    if (n_probes > 0) {
        for (std::size_t i = 0; i < 3; ++i) {
            if (readbacks_[i].state == 0) {
                slot = i;
                break;
            }
        }
    }
    if (slot) {
        wgpuCommandEncoderCopyBufferToBuffer(
            enc, stats_, 0, readbacks_[*slot].buffer, 0, n_probes * 8);
    }
    WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(queue_, 1, &cmd);
    wgpuCommandEncoderRelease(enc);

    const auto arm = [&](WGPUBuffer buffer, std::uint8_t& state) {
        state = 1;
        WGPUBufferMapCallbackInfo info{};
        info.mode = WGPUCallbackMode_AllowProcessEvents;
        info.callback = &on_mapped;
        info.userdata1 = &state;
        wgpuBufferMapAsync(buffer, WGPUMapMode_Read, 0, WGPU_WHOLE_MAP_SIZE, info);
    };
    if (slot) {
        Readback& r = readbacks_[*slot];
        r.keys.clear();
        for (const std::uint32_t p : sc.probe_list) {
            r.keys.push_back(data.probes[p].first);
        }
        arm(r.buffer, r.state);
    }
    if (time_this && timing_) {
        timing_->large = area.area() >= screen.area() * 0.25f;
        arm(timing_->read, timing_->state);
    }
    frame_stats = fs;
}

}  // namespace fluido
