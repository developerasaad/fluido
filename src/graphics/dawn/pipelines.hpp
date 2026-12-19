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
    WGPURenderPipeline clear() const { return clear_.get(); }
    WGPURenderPipeline layer() const { return layer_.get(); }
    // The output conversion runs into the target's native format; one
    // pipeline exists per supported target format.
    WGPURenderPipeline output(TargetFormat target_format) const;

    WGPUBindGroupLayout params_layout() const {
        return params_layout_.get();
    }
    WGPUBindGroupLayout source_layout() const {
        return source_layout_.get();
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

private:
    ShaderModuleHandle module_;
    RenderPipelineHandle shape_;
    RenderPipelineHandle mask_;
    RenderPipelineHandle image_;
    RenderPipelineHandle clear_;
    RenderPipelineHandle layer_;
    RenderPipelineHandle output_rgba8_;
    RenderPipelineHandle output_rgba16_;
    BindGroupLayoutHandle params_layout_;
    BindGroupLayoutHandle source_layout_;
    PipelineLayoutHandle params_pipeline_layout_;
    PipelineLayoutHandle source_pipeline_layout_;
    SamplerHandle nearest_;
    SamplerHandle linear_;
};

} // namespace fluido::graphics::dawn_backend
