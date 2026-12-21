// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend header: the cached static pipeline set of the renderer,
// compiled once at renderer creation from the embedded WGSL. Pipelines are
// never created per frame. The two bind group layouts are shared: group 0
// carries the draw-parameter storage buffer, group 1 the sampled source of
// the draw (mask, image, layer or scene texture).

#include "handles.hpp"

#include <fluido/graphics/renderer.hpp> // TargetFormat of the output targets

#include <string>

namespace fluido::graphics::dawn_backend {

class Pipelines {
public:
    // Compiles the shader module and the six pipelines against the scene
    // format, draining a validation error scope around the module so a
    // shader compilation failure is reported verbatim. Returns false with
    // a message when creation or validation failed; the renderer treats
    // that as a fatal create error.
    [[nodiscard]] bool initialize(WGPUInstance instance, WGPUDevice device,
                                  WGPUTextureFormat scene_format,
                                  std::string& failure);

    WGPURenderPipeline shape() const { return shape_.get(); }
    WGPURenderPipeline mask() const { return mask_.get(); }
    WGPURenderPipeline image() const { return image_.get(); }
    // Glyph draws: the atlas-sampled quad pipeline (vs_glyph entry).
    WGPURenderPipeline glyph() const { return glyph_.get(); }
    WGPURenderPipeline clear() const { return clear_.get(); }
    WGPURenderPipeline layer() const { return layer_.get(); }
    // Material pass pipelines: the backdrop seed, the two blur-chain
    // stages and the material shader itself.
    WGPURenderPipeline seed() const { return seed_.get(); }
    WGPURenderPipeline downsample() const { return downsample_.get(); }
    WGPURenderPipeline upsample() const { return upsample_.get(); }
    WGPURenderPipeline material() const { return material_.get(); }
    // The debug luminance statistics compute shader.
    WGPUComputePipeline luminance() const { return luminance_.get(); }
    // The output conversion runs into the target's native format; one
    // pipeline exists per supported target format.
    WGPURenderPipeline output(TargetFormat target_format) const;
    // The external-backdrop seed pass of the composited embedding mode.
    WGPURenderPipeline backdrop_seed() const {
        return backdrop_seed_.get();
    }

    WGPUBindGroupLayout params_layout() const {
        return params_layout_.get();
    }
    WGPUBindGroupLayout source_layout() const {
        return source_layout_.get();
    }
    // The blur bind group: fine and coarse textures plus the sampler.
    WGPUBindGroupLayout blur_layout() const { return blur_layout_.get(); }
    // The material records bind group (parameters and shapes storages).
    WGPUBindGroupLayout materials_layout() const {
        return materials_layout_.get();
    }
    // The luminance bind group layout (uniform, statistics storage,
    // measured texture and sampler).
    WGPUBindGroupLayout luminance_layout() const {
        return luminance_layout_.get();
    }
    WGPUSampler nearest_sampler() const { return nearest_.get(); }
    WGPUSampler linear_sampler() const { return linear_.get(); }

    // Bind group of the parameter storage buffer for group 0.
    [[nodiscard]] BindGroupHandle make_params_group(
        WGPUDevice device, WGPUBuffer buffer) const;
    // Bind group of a sampled source for group 1.
    [[nodiscard]] BindGroupHandle make_source_group(
        WGPUDevice device, WGPUTextureView view,
        WGPUSampler sampler) const;
    // Bind group of the blur chain (fine texture, sampler, coarse
    // texture) for the blur pipeline's group 1.
    [[nodiscard]] BindGroupHandle make_blur_group(
        WGPUDevice device, WGPUTextureView fine, WGPUTextureView second,
        WGPUSampler sampler) const;
    // Bind group of the material records (parameters and shapes).
    [[nodiscard]] BindGroupHandle make_materials_group(
        WGPUDevice device, WGPUBuffer parameters, WGPUBuffer shapes) const;
    // Bind group of the luminance measurement (info uniform, statistics
    // storage, measured texture and sampler).
    [[nodiscard]] BindGroupHandle make_luminance_group(
        WGPUDevice device, WGPUBuffer info, WGPUBuffer stats,
        WGPUTextureView measured, WGPUSampler sampler) const;

private:
    ShaderModuleHandle module_;
    RenderPipelineHandle shape_;
    RenderPipelineHandle mask_;
    RenderPipelineHandle image_;
    RenderPipelineHandle glyph_;
    RenderPipelineHandle clear_;
    RenderPipelineHandle layer_;
    RenderPipelineHandle seed_;
    RenderPipelineHandle downsample_;
    RenderPipelineHandle upsample_;
    RenderPipelineHandle material_;
    ComputePipelineHandle luminance_;
    RenderPipelineHandle output_rgba8_;
    RenderPipelineHandle output_rgba16_;
    RenderPipelineHandle output_bgra8_;
    // The external-backdrop seed of the composited embedding mode: writes
    // the authorized imported surface into the persistent scene texture.
    RenderPipelineHandle backdrop_seed_;
    BindGroupLayoutHandle params_layout_;
    BindGroupLayoutHandle source_layout_;
    BindGroupLayoutHandle blur_layout_;
    BindGroupLayoutHandle materials_layout_;
    BindGroupLayoutHandle luminance_layout_;
    BindGroupLayoutHandle empty_luminance_layout_;
    PipelineLayoutHandle params_pipeline_layout_;
    PipelineLayoutHandle source_pipeline_layout_;
    PipelineLayoutHandle blur_pipeline_layout_;
    PipelineLayoutHandle material_pipeline_layout_;
    PipelineLayoutHandle luminance_pipeline_layout_;
    SamplerHandle nearest_;
    SamplerHandle linear_;
};

} // namespace fluido::graphics::dawn_backend
