// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend header: the frame pass encoder. Walks the resolved
// render plan, opens the scene and isolated-group layer passes, rasterizes
// and uploads path/stroke coverage masks (cached by exact geometry), and
// encodes the draws plus the single output conversion pass.

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "handles.hpp"
#include "images.hpp"
#include "pipelines.hpp"
#include "texture_pool.hpp"

#include "../path_geometry.hpp"
#include "../render_plan.hpp"

#include <fluido/graphics/renderer.hpp>

namespace fluido::graphics::dawn_backend {

// CPU mirror of the WGSL DrawParams record; the layout order matches the
// WGSL struct member order exactly.
struct GpuDrawParams {
    float quad[8];
    float color[4];
    float bounds[4];
    float shape[4];
    float uv[4];
    float inv[4];
    float inv_t[4];
};
static_assert(sizeof(GpuDrawParams) == 128, "storage layout drift");

// Exact cache key of one rasterized coverage mask.
struct MaskKey {
    bool is_stroke = false;
    FillRule rule = FillRule::Winding;
    StrokeStyle stroke{};
    std::vector<Polygon> polygons{};

    friend bool operator==(const MaskKey& a, const MaskKey& b) noexcept {
        return a.is_stroke == b.is_stroke && a.rule == b.rule &&
               a.stroke == b.stroke && a.polygons == b.polygons;
    }
};

struct MaskEntry {
    TextureHandle texture;
    TextureViewHandle view;
    BindGroupHandle group;
    float origin_x = 0.0F; // target-space quad the mask covers
    float origin_y = 0.0F;
    float extent_x = 0.0F;
    float extent_y = 0.0F;
};

// Bounded cache of rasterized masks; lookups compare the exact key, so
// reuse correctness never depends on the hash.
class MaskCache {
public:
    static constexpr std::size_t kMaxEntries = 64;

    [[nodiscard]] MaskEntry* find(const MaskKey& key);
    MaskEntry& insert(const MaskKey& key, MaskEntry&& entry);

private:
    std::unordered_map<std::uint64_t, std::pair<MaskKey, MaskEntry>> entries_;
};

class PassEncoder {
public:
    struct Inputs {
        WGPUDevice device = nullptr;
        WGPUQueue queue = nullptr;
        const Pipelines* pipelines = nullptr;
        WGPUBindGroup params_group = nullptr; // group 0 of every pass
        const RenderPlan* plan = nullptr;
        PixelSize extent{};
        Rect damage_bounds{}; // target-space; the whole extent on full
        bool full_damage = true;
        WGPUTextureView scene_view = nullptr;
        WGPUBindGroup scene_source_group = nullptr; // sampled scene at output
        WGPUTextureView target_view = nullptr;
        ImageRegistry* images = nullptr;
        MaskCache* masks = nullptr;
        TexturePool* pool = nullptr;
    };

    explicit PassEncoder(const Inputs& inputs);

    // Encodes the scene, layer and output passes onto the encoder. Draw
    // parameters are appended to params(); the caller writes them into the
    // parameter buffer before submission.
    [[nodiscard]] Result<void> encode(WGPUCommandEncoder encoder,
                                      const RenderTarget& target,
                                      const RenderOptions& options);

    const std::vector<GpuDrawParams>& params() const noexcept {
        return params_;
    }
    // Layer textures held open during encoding; the caller returns them to
    // the pool after the encoder is finished and submitted.
    std::vector<TexturePool::Entry> take_used_layers() {
        return std::move(layers_in_use_);
    }
    std::uint32_t render_passes() const noexcept { return render_passes_; }
    std::uint32_t draw_calls() const noexcept { return draw_calls_; }
    std::uint32_t uploads() const noexcept { return uploads_; }

private:
    struct LayerFrame {
        TexturePool::Entry texture;
        BindGroupHandle group;
    };

    [[nodiscard]] GpuDrawParams& append_param();
    void begin_pass(WGPUCommandEncoder encoder, WGPUTextureView view,
                    bool clear, const char* label);
    void begin_scene_pass(WGPUCommandEncoder encoder, bool clear);
    void end_open_pass();
    [[nodiscard]] Rect scissor_rect(const Rect& bounds) const;
    void set_scissor(WGPURenderPassEncoder pass, const Rect& scissor);

    [[nodiscard]] Result<void> encode_draw(const PlanDraw& draw);
    void draw_quad(const Rect& scissor, WGPURenderPipeline pipeline,
                   WGPUBindGroup source_group);
    void set_quad(GpuDrawParams& p, float x0, float y0, float x1, float y1);
    void set_quad_corners(GpuDrawParams& p, const Point& top_left,
                          const Point& top_right, const Point& bottom_left,
                          const Point& bottom_right);
    void set_extent(GpuDrawParams& p);

    [[nodiscard]] Result<const MaskEntry*> ensure_mask(const PlanDraw& draw);
    [[nodiscard]] Result<MaskEntry> rasterize_mask(const MaskKey& key);

    Inputs inputs_;
    std::vector<GpuDrawParams> params_;
    std::vector<TexturePool::Entry> layers_in_use_;
    std::vector<BindGroupHandle> layer_groups_;
    WGPURenderPassEncoder scene_pass_ = nullptr;
    std::uint32_t render_passes_ = 0;
    std::uint32_t draw_calls_ = 0;
    std::uint32_t uploads_ = 0;
};

} // namespace fluido::graphics::dawn_backend
