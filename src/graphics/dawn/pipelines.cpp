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
extern const char* const blur_wgsl;
extern const char* const glass_wgsl;
extern const char* const luminance_wgsl;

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
                               std::string(composite_wgsl) + "\n" +
                               std::string(blur_wgsl) + "\n" +
                               std::string(glass_wgsl) + "\n" +
                               std::string(luminance_wgsl) + "\n";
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
    // Group 1 (blur variant): the fine source, the sampler and the coarse
    // second texture of the blur-chain stages.
    {
        WGPUBindGroupLayoutEntry entries[3]{};
        entries[0].binding = 0;
        entries[0].visibility = WGPUShaderStage_Fragment;
        entries[0].texture.sampleType = WGPUTextureSampleType_Float;
        entries[0].texture.viewDimension = WGPUTextureViewDimension_2D;
        entries[1].binding = 1;
        entries[1].visibility = WGPUShaderStage_Fragment;
        entries[1].sampler.type = WGPUSamplerBindingType_Filtering;
        entries[2].binding = 2;
        entries[2].visibility = WGPUShaderStage_Fragment;
        entries[2].texture.sampleType = WGPUTextureSampleType_Float;
        entries[2].texture.viewDimension = WGPUTextureViewDimension_2D;
        WGPUBindGroupLayoutDescriptor desc{};
        desc.label = sv("blur-layout");
        desc.entryCount = 3;
        desc.entries = entries;
        blur_layout_ =
            BindGroupLayoutHandle(wgpuDeviceCreateBindGroupLayout(device, &desc));
        if (!blur_layout_) {
            failure = "blur bind group layout creation failed";
            return false;
        }
    }
    // Group 2 (material): the material parameter and shape storages.
    {
        WGPUBindGroupLayoutEntry entries[2]{};
        entries[0].binding = 0;
        entries[0].visibility = WGPUShaderStage_Fragment;
        entries[0].buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
        entries[1].binding = 1;
        entries[1].visibility = WGPUShaderStage_Fragment;
        entries[1].buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
        WGPUBindGroupLayoutDescriptor desc{};
        desc.label = sv("materials-layout");
        desc.entryCount = 2;
        desc.entries = entries;
        materials_layout_ = BindGroupLayoutHandle(
            wgpuDeviceCreateBindGroupLayout(device, &desc));
        if (!materials_layout_) {
            failure = "materials bind group layout creation failed";
            return false;
        }
    }
    // Group 3 (luminance): the uniform info, the statistics storage, the
    // measured texture and the sampler of the debug statistics shader.
    {
        WGPUBindGroupLayoutEntry entries[4]{};
        entries[0].binding = 0;
        entries[0].visibility = WGPUShaderStage_Compute;
        entries[0].buffer.type = WGPUBufferBindingType_Uniform;
        entries[1].binding = 1;
        entries[1].visibility = WGPUShaderStage_Compute;
        entries[1].buffer.type = WGPUBufferBindingType_Storage;
        entries[2].binding = 2;
        entries[2].visibility = WGPUShaderStage_Compute;
        entries[2].texture.sampleType = WGPUTextureSampleType_Float;
        entries[2].texture.viewDimension = WGPUTextureViewDimension_2D;
        entries[3].binding = 3;
        entries[3].visibility = WGPUShaderStage_Compute;
        entries[3].sampler.type = WGPUSamplerBindingType_NonFiltering;
        WGPUBindGroupLayoutDescriptor desc{};
        desc.label = sv("luminance-layout");
        desc.entryCount = 4;
        desc.entries = entries;
        luminance_layout_ = BindGroupLayoutHandle(
            wgpuDeviceCreateBindGroupLayout(device, &desc));
        if (!luminance_layout_) {
            failure = "luminance bind group layout creation failed";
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
    {
        WGPUBindGroupLayout layouts[2] = {params_layout_.get(),
                                           blur_layout_.get()};
        WGPUPipelineLayoutDescriptor desc{};
        desc.label = sv("blur-pipeline-layout");
        desc.bindGroupLayoutCount = 2;
        desc.bindGroupLayouts = layouts;
        blur_pipeline_layout_ = PipelineLayoutHandle(
            wgpuDeviceCreatePipelineLayout(device, &desc));
        if (!blur_pipeline_layout_) {
            failure = "blur pipeline layout creation failed";
            return false;
        }
    }
    {
        WGPUBindGroupLayout layouts[3] = {params_layout_.get(),
                                           source_layout_.get(),
                                           materials_layout_.get()};
        WGPUPipelineLayoutDescriptor desc{};
        desc.label = sv("material-pipeline-layout");
        desc.bindGroupLayoutCount = 3;
        desc.bindGroupLayouts = layouts;
        material_pipeline_layout_ = PipelineLayoutHandle(
            wgpuDeviceCreatePipelineLayout(device, &desc));
        if (!material_pipeline_layout_) {
            failure = "material pipeline layout creation failed";
            return false;
        }
    }
    // The luminance compute pipeline uses group 3; the three leading
    // groups of its layout are empty (nothing before group 3 is declared
    // by the shader).
    {
        WGPUBindGroupLayout empty = nullptr;
        {
            WGPUBindGroupLayoutDescriptor desc{};
            desc.label = sv("empty-layout");
            desc.entryCount = 0;
            desc.entries = nullptr;
            empty = wgpuDeviceCreateBindGroupLayout(device, &desc);
        }
        if (empty == nullptr) {
            failure = "empty bind group layout creation failed";
            return false;
        }
        // Kept alive by the pipeline layout below through member order.
        empty_luminance_layout_ = BindGroupLayoutHandle(empty);
        WGPUBindGroupLayout layouts[4] = {empty, empty, empty,
                                          luminance_layout_.get()};
        WGPUPipelineLayoutDescriptor desc{};
        desc.label = sv("luminance-pipeline-layout");
        desc.bindGroupLayoutCount = 4;
        desc.bindGroupLayouts = layouts;
        luminance_pipeline_layout_ = PipelineLayoutHandle(
            wgpuDeviceCreatePipelineLayout(device, &desc));
        if (!luminance_pipeline_layout_) {
            failure = "luminance pipeline layout creation failed";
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
                                   const WGPUBlendState* blend,
                                   const char* vertex_entry = "vs_main") {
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
        desc.vertex.entryPoint = sv(vertex_entry);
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
    glyph_ = RenderPipelineHandle(
        make_pipeline("glyph-fill", "fs_glyph", source_pipeline_layout_.get(),
                      &over, "vs_glyph"));
    image_ = RenderPipelineHandle(
        make_pipeline("image-draw", "fs_image", source_pipeline_layout_.get(), &over));
    // The clear write replaces the damaged scene content with transparent
    // zero; no blend state means the store replaces.
    clear_ = RenderPipelineHandle(
        make_pipeline("damage-clear", "fs_clear", params_pipeline_layout_.get(), nullptr));
    layer_ = RenderPipelineHandle(
        make_pipeline("layer-composite", "fs_layer", source_pipeline_layout_.get(), &over));
    // Material pass pipelines: the seed and the two blur stages store
    // without blending (each level is written once); the material shader
    // composites onto the scene with the premultiplied over blend.
    seed_ = RenderPipelineHandle(
        make_pipeline("backdrop-seed", "fs_seed", blur_pipeline_layout_.get(), nullptr));
    downsample_ = RenderPipelineHandle(
        make_pipeline("blur-downsample", "fs_downsample",
                      blur_pipeline_layout_.get(), nullptr));
    upsample_ = RenderPipelineHandle(
        make_pipeline("blur-upsample", "fs_upsample",
                      blur_pipeline_layout_.get(), nullptr));
    material_ = RenderPipelineHandle(
        make_pipeline("material-pass", "fs_material",
                      material_pipeline_layout_.get(), &over));
    // The output conversion stores into the target without blending; the
    // pipeline's color format must match the target attachment, so one
    // variant exists per native target format.
    const auto make_output_entry = [&](const char* label,
                                       WGPUTextureFormat format,
                                       const char* entry_point) {
        WGPUColorTargetState target{};
        target.format = format;
        target.writeMask = WGPUColorWriteMask_All;
        WGPUFragmentState fragment{};
        fragment.module = module_.get();
        fragment.entryPoint = sv(entry_point);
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
    const auto make_output = [&](const char* label,
                                 WGPUTextureFormat format) {
        return make_output_entry(label, format, "fs_output");
    };
    output_rgba8_ =
        RenderPipelineHandle(make_output("output-rgba8", WGPUTextureFormat_RGBA8Unorm));
    output_rgba16_ = RenderPipelineHandle(
        make_output("output-rgba16", WGPUTextureFormat_RGBA16Float));
    output_bgra8_ = RenderPipelineHandle(
        make_output_entry("output-bgra8", WGPUTextureFormat_BGRA8Unorm,
                          "fs_output_bgra"));
    // The external-backdrop seed writes into the scene format through the
    // source bind group layout (imported surface view + sampler).
    backdrop_seed_ = RenderPipelineHandle(make_output_entry(
        "external-backdrop-seed", WGPUTextureFormat_RGBA16Float,
        "fs_external_seed"));

    // The debug luminance statistics compute pipeline. A validation
    // failure would otherwise surface later as an invalid-object cascade,
    // so the creation runs inside a drained error scope.
    {
        wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
        WGPUComputePipelineDescriptor desc{};
        desc.label = sv("luminance-compute");
        desc.layout = luminance_pipeline_layout_.get();
        desc.compute.module = module_.get();
        desc.compute.entryPoint = sv("fs_luminance");
        luminance_ = ComputePipelineHandle(
            wgpuDeviceCreateComputePipeline(device, &desc));
        ModuleScopeOutcome outcome;
        WGPUPopErrorScopeCallbackInfo pop_info{};
        pop_info.mode = WGPUCallbackMode_WaitAnyOnly;
        pop_info.callback = &on_module_error;
        pop_info.userdata1 = &outcome;
        const WGPUFuture pop_future = wgpuDevicePopErrorScope(device, pop_info);
        wait_future(instance, pop_future);
        if (!luminance_ || (outcome.called && !outcome.ok)) {
            failure = std::string("luminance compute pipeline creation "
                                  "failed: ") +
                      outcome.message;
            return false;
        }
    }

    if (!shape_ || !mask_ || !glyph_ || !image_ || !clear_ || !layer_ ||
        !seed_ || !downsample_ || !upsample_ || !material_ ||
        !output_rgba8_ || !output_rgba16_ || !output_bgra8_ ||
        !backdrop_seed_) {
        failure = "render pipeline creation failed";
        return false;
    }
    return true;
}

WGPURenderPipeline Pipelines::output(TargetFormat target_format) const {
    if (target_format == TargetFormat::Rgba16FloatLinear) {
        return output_rgba16_.get();
    }
    if (target_format == TargetFormat::Bgra8SrgbEncoded) {
        return output_bgra8_.get();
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

BindGroupHandle Pipelines::make_blur_group(WGPUDevice device,
                                           WGPUTextureView fine,
                                           WGPUTextureView second,
                                           WGPUSampler sampler) const {
    WGPUBindGroupEntry entries[3]{};
    entries[0].binding = 0;
    entries[0].textureView = fine;
    entries[1].binding = 1;
    entries[1].sampler = sampler;
    entries[2].binding = 2;
    entries[2].textureView = second;
    WGPUBindGroupDescriptor desc{};
    desc.label = sv("blur-group");
    desc.layout = blur_layout_.get();
    desc.entryCount = 3;
    desc.entries = entries;
    return BindGroupHandle(wgpuDeviceCreateBindGroup(device, &desc));
}

BindGroupHandle Pipelines::make_materials_group(WGPUDevice device,
                                               WGPUBuffer parameters,
                                               WGPUBuffer shapes) const {
    WGPUBindGroupEntry entries[2]{};
    entries[0].binding = 0;
    entries[0].buffer = parameters;
    entries[0].offset = 0;
    entries[0].size = WGPU_WHOLE_SIZE;
    entries[1].binding = 1;
    entries[1].buffer = shapes;
    entries[1].offset = 0;
    entries[1].size = WGPU_WHOLE_SIZE;
    WGPUBindGroupDescriptor desc{};
    desc.label = sv("materials-group");
    desc.layout = materials_layout_.get();
    desc.entryCount = 2;
    desc.entries = entries;
    return BindGroupHandle(wgpuDeviceCreateBindGroup(device, &desc));
}

BindGroupHandle Pipelines::make_luminance_group(
    WGPUDevice device, WGPUBuffer info, WGPUBuffer stats,
    WGPUTextureView measured, WGPUSampler sampler) const {
    WGPUBindGroupEntry entries[4]{};
    entries[0].binding = 0;
    entries[0].buffer = info;
    entries[0].offset = 0;
    entries[0].size = WGPU_WHOLE_SIZE;
    entries[1].binding = 1;
    entries[1].buffer = stats;
    entries[1].offset = 0;
    entries[1].size = WGPU_WHOLE_SIZE;
    entries[2].binding = 2;
    entries[2].textureView = measured;
    entries[3].binding = 3;
    entries[3].sampler = sampler;
    WGPUBindGroupDescriptor desc{};
    desc.label = sv("luminance-group");
    desc.layout = luminance_layout_.get();
    desc.entryCount = 4;
    desc.entries = entries;
    return BindGroupHandle(wgpuDeviceCreateBindGroup(device, &desc));
}

} // namespace fluido::graphics::dawn_backend
