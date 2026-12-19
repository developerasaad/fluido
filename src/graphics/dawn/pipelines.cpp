// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "pipelines.hpp"

#include <cstring>
#include <string>

namespace fluido::graphics::dawn_backend {

// The embedded WGSL sources of shaders/, declared by the generated header
// of cmake/embed_shaders.cmake and defined in shader_sources.cpp.
extern const char* const common_wgsl;
extern const char* const shape_wgsl;
extern const char* const composite_wgsl;

namespace {

WGPUShaderModule make_module(WGPUDevice device, const char* label,
                             const std::string& code) {
    WGPUShaderSourceWGSL wgsl{};
    wgsl.chain.sType = WGPUSType_ShaderSourceWGSL;
    wgsl.code = WGPUStringView{code.data(), code.length()};
    WGPUShaderModuleDescriptor desc{};
    desc.label = sv(label);
    desc.nextInChain = &wgsl.chain;
    return wgpuDeviceCreateShaderModule(device, &desc);
}

// Blocks until the future completes; creation-time use only.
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

struct ModuleScopeOutcome {
    bool called = false;
    bool ok = true;
    char message[512]{};
};

void on_module_error(WGPUPopErrorScopeStatus status, WGPUErrorType type,
                     WGPUStringView message, void* userdata1, void*) {
    auto* out = static_cast<ModuleScopeOutcome*>(userdata1);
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

WGPUBlendState premultiplied_over() {
    WGPUBlendState blend{};
    blend.color.operation = WGPUBlendOperation_Add;
    blend.color.srcFactor = WGPUBlendFactor_One;
    blend.color.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
    blend.alpha.operation = WGPUBlendOperation_Add;
    blend.alpha.srcFactor = WGPUBlendFactor_One;
    blend.alpha.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
    return blend;
}

} // namespace

bool Pipelines::initialize(WGPUInstance instance, WGPUDevice device,
                           WGPUTextureFormat scene_format,
                           std::string& failure) {
    const std::string source = std::string(common_wgsl) + "\n" +
                               std::string(shape_wgsl) + "\n" +
                               std::string(composite_wgsl) + "\n";
    wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
    module_ = ShaderModuleHandle(
        make_module(device, "fluido-draw-shaders", source));
    if (!module_) {
        failure = "WGSL module creation failed";
        return false;
    }
    {
        ModuleScopeOutcome outcome;
        WGPUPopErrorScopeCallbackInfo pop_info{};
        pop_info.mode = WGPUCallbackMode_WaitAnyOnly;
        pop_info.callback = &on_module_error;
        pop_info.userdata1 = &outcome;
        const WGPUFuture pop_future =
            wgpuDevicePopErrorScope(device, pop_info);
        wait_future(instance, pop_future);
        if (outcome.called && !outcome.ok) {
            failure = std::string("WGSL compilation failed: ") +
                      outcome.message;
            return false;
        }
        if (!outcome.called) {
            failure = "WGSL module error scope outcome did not arrive";
            return false;
        }
    }

    // Group 0: the draw-parameter storage read by vertex and fragment.
    {
        WGPUBindGroupLayoutEntry entry{};
        entry.binding = 0;
        entry.visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
        entry.buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
        WGPUBindGroupLayoutDescriptor desc{};
        desc.label = sv("params-layout");
        desc.entryCount = 1;
        desc.entries = &entry;
        params_layout_ =
            BindGroupLayoutHandle(wgpuDeviceCreateBindGroupLayout(device, &desc));
        if (!params_layout_) {
            failure = "params bind group layout creation failed";
            return false;
        }
    }
    // Group 1: the sampled source texture and sampler.
    {
        WGPUBindGroupLayoutEntry entries[2]{};
        entries[0].binding = 0;
        entries[0].visibility = WGPUShaderStage_Fragment;
        entries[0].texture.sampleType = WGPUTextureSampleType_Float;
        entries[0].texture.viewDimension = WGPUTextureViewDimension_2D;
        entries[1].binding = 1;
        entries[1].visibility = WGPUShaderStage_Fragment;
        entries[1].sampler.type = WGPUSamplerBindingType_Filtering;
        WGPUBindGroupLayoutDescriptor desc{};
        desc.label = sv("source-layout");
        desc.entryCount = 2;
        desc.entries = entries;
        source_layout_ =
            BindGroupLayoutHandle(wgpuDeviceCreateBindGroupLayout(device, &desc));
        if (!source_layout_) {
            failure = "source bind group layout creation failed";
            return false;
        }
    }
    {
        WGPUBindGroupLayout layout = params_layout_.get();
        WGPUPipelineLayoutDescriptor desc{};
        desc.label = sv("params-pipeline-layout");
        desc.bindGroupLayoutCount = 1;
        desc.bindGroupLayouts = &layout;
        params_pipeline_layout_ = PipelineLayoutHandle(
            wgpuDeviceCreatePipelineLayout(device, &desc));
        if (!params_pipeline_layout_) {
            failure = "params pipeline layout creation failed";
            return false;
        }
    }
    {
        WGPUBindGroupLayout layouts[2] = {params_layout_.get(),
                                           source_layout_.get()};
        WGPUPipelineLayoutDescriptor desc{};
        desc.label = sv("source-pipeline-layout");
        desc.bindGroupLayoutCount = 2;
        desc.bindGroupLayouts = layouts;
        source_pipeline_layout_ = PipelineLayoutHandle(
            wgpuDeviceCreatePipelineLayout(device, &desc));
        if (!source_pipeline_layout_) {
            failure = "source pipeline layout creation failed";
            return false;
        }
    }
    // Samplers: nearest for rasterized coverage masks (one mask texel per
    // pass pixel), linear for images, layers and the scene.
    {
        WGPUSamplerDescriptor nearest_desc{};
        nearest_desc.label = sv("mask-sampler");
        nearest_desc.magFilter = WGPUFilterMode_Nearest;
        nearest_desc.minFilter = WGPUFilterMode_Nearest;
        nearest_desc.mipmapFilter = WGPUMipmapFilterMode_Nearest;
        nearest_desc.maxAnisotropy = 1;
        nearest_ = SamplerHandle(wgpuDeviceCreateSampler(device, &nearest_desc));
        WGPUSamplerDescriptor linear_desc{};
        linear_desc.label = sv("source-sampler");
        linear_desc.magFilter = WGPUFilterMode_Linear;
        linear_desc.minFilter = WGPUFilterMode_Linear;
        linear_desc.mipmapFilter = WGPUMipmapFilterMode_Nearest;
        linear_desc.maxAnisotropy = 1;
        linear_ = SamplerHandle(wgpuDeviceCreateSampler(device, &linear_desc));
        if (!nearest_ || !linear_) {
            failure = "sampler creation failed";
            return false;
        }
    }

    // The pipeline factory shared by all draw pipelines; only the fragment
    // entry, layout and blend state differ.
    const auto make_pipeline = [&](const char* label, const char* entry,
                                   WGPUPipelineLayout layout,
                                   const WGPUBlendState* blend) {
        WGPUColorTargetState target{};
        target.format = scene_format;
        target.writeMask = WGPUColorWriteMask_All;
        target.blend = blend;
        WGPUFragmentState fragment{};
        fragment.module = module_.get();
        fragment.entryPoint = sv(entry);
        fragment.targetCount = 1;
        fragment.targets = &target;
        WGPURenderPipelineDescriptor desc{};
        desc.label = sv(label);
        desc.layout = layout;
        desc.vertex.module = module_.get();
        desc.vertex.entryPoint = sv("vs_main");
        desc.primitive.topology = WGPUPrimitiveTopology_TriangleStrip;
        desc.primitive.frontFace = WGPUFrontFace_CCW;
        desc.multisample.count = 1;
        desc.multisample.mask = 0xFFFFFFFFu;
        desc.fragment = &fragment;
        return wgpuDeviceCreateRenderPipeline(device, &desc);
    };

    const WGPUBlendState over = premultiplied_over();
    shape_ = RenderPipelineHandle(
        make_pipeline("shape-fill", "fs_shape", params_pipeline_layout_.get(), &over));
    mask_ = RenderPipelineHandle(
        make_pipeline("mask-fill", "fs_mask", source_pipeline_layout_.get(), &over));
    image_ = RenderPipelineHandle(
        make_pipeline("image-draw", "fs_image", source_pipeline_layout_.get(), &over));
    // The clear write replaces the damaged scene content with transparent
    // zero; no blend state means the store replaces.
    clear_ = RenderPipelineHandle(
        make_pipeline("damage-clear", "fs_clear", params_pipeline_layout_.get(), nullptr));
    layer_ = RenderPipelineHandle(
        make_pipeline("layer-composite", "fs_layer", source_pipeline_layout_.get(), &over));
    // The output conversion stores into the target without blending; the
    // pipeline's color format must match the target attachment, so one
    // variant exists per native target format.
    const auto make_output = [&](const char* label,
                                 WGPUTextureFormat format) {
        WGPUColorTargetState target{};
        target.format = format;
        target.writeMask = WGPUColorWriteMask_All;
        WGPUFragmentState fragment{};
        fragment.module = module_.get();
        fragment.entryPoint = sv("fs_output");
        fragment.targetCount = 1;
        fragment.targets = &target;
        WGPURenderPipelineDescriptor desc{};
        desc.label = sv(label);
        desc.layout = source_pipeline_layout_.get();
        desc.vertex.module = module_.get();
        desc.vertex.entryPoint = sv("vs_main");
        desc.primitive.topology = WGPUPrimitiveTopology_TriangleStrip;
        desc.primitive.frontFace = WGPUFrontFace_CCW;
        desc.multisample.count = 1;
        desc.multisample.mask = 0xFFFFFFFFu;
        desc.fragment = &fragment;
        return wgpuDeviceCreateRenderPipeline(device, &desc);
    };
    output_rgba8_ =
        RenderPipelineHandle(make_output("output-rgba8", WGPUTextureFormat_RGBA8Unorm));
    output_rgba16_ = RenderPipelineHandle(
        make_output("output-rgba16", WGPUTextureFormat_RGBA16Float));

    if (!shape_ || !mask_ || !image_ || !clear_ || !layer_ || !output_rgba8_ ||
        !output_rgba16_) {
        failure = "render pipeline creation failed";
        return false;
    }
    return true;
}

WGPURenderPipeline Pipelines::output(TargetFormat target_format) const {
    if (target_format == TargetFormat::Rgba16FloatLinear) {
        return output_rgba16_.get();
    }
    return output_rgba8_.get();
}

BindGroupHandle Pipelines::make_params_group(WGPUDevice device,
                                             WGPUBuffer buffer) const {
    WGPUBindGroupEntry entry{};
    entry.binding = 0;
    entry.buffer = buffer;
    entry.offset = 0;
    entry.size = WGPU_WHOLE_SIZE;
    WGPUBindGroupDescriptor desc{};
    desc.label = sv("params-group");
    desc.layout = params_layout_.get();
    desc.entryCount = 1;
    desc.entries = &entry;
    return BindGroupHandle(wgpuDeviceCreateBindGroup(device, &desc));
}

BindGroupHandle Pipelines::make_source_group(WGPUDevice device,
                                             WGPUTextureView view,
                                             WGPUSampler sampler) const {
    WGPUBindGroupEntry entries[2]{};
    entries[0].binding = 0;
    entries[0].textureView = view;
    entries[1].binding = 1;
    entries[1].sampler = sampler;
    WGPUBindGroupDescriptor desc{};
    desc.label = sv("source-group");
    desc.layout = source_layout_.get();
    desc.entryCount = 2;
    desc.entries = entries;
    return BindGroupHandle(wgpuDeviceCreateBindGroup(device, &desc));
}

} // namespace fluido::graphics::dawn_backend
