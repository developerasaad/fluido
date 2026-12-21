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

#include "glyph_atlas.hpp"
#include "handles.hpp"
#include "images.hpp"
#include "pipelines.hpp"
#include "texture_pool.hpp"

#include "../path_geometry.hpp"
#include "../render_plan.hpp"

#include <fluido/graphics/renderer.hpp>

namespace fluido {
class TextSystem;
}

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

// CPU mirrors of the WGSL material records; layout order matches the
// WGSL struct member order exactly.
struct GpuMatParams {
    float color[4];
    float mat[4];
    float optics[4];
    float shadow[4];
    float group[4];
    float capture[4];
};
static_assert(sizeof(GpuMatParams) == 96, "storage layout drift");

struct GpuMatShape {
    float bounds[4];
    float shape[4];
    float inv[4];
    float inv_t[4];
};
static_assert(sizeof(GpuMatShape) == 64, "storage layout drift");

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
        // Graphics/text seam: the frame's glyph source lease and the
        // renderer's glyph atlas. Null atlas means "no text draws", which
        // the plan guarantees when the frame carries no text lease.
        TextSystem* text = nullptr;
        GlyphAtlas* glyph_atlas = nullptr;
        // Material pass context: the material records bind group, the
        // scale for logical-unit parameters and the seeded backdrop color
        // (zero alpha on transparent targets: the raw scene is the
        // backdrop and the tint fallback applies).
        WGPUBindGroup materials_group = nullptr;
        WGPUTextureView dummy_view = nullptr; // sampled by shadow-only solids
        Color backdrop_seed{};
        float scale = 1.0F;
        // The authorized external backdrop of the composited embedding
        // mode (ARCHITECTURE.txt section 7.2): when set, the scene's base is
        // seeded from this imported view instead of a cleared color, and
        // the granted region's output replaces the destination once. Null
        // for every isolated mode.
        WGPUTextureView external_backdrop = nullptr;
        WGPUBindGroup external_backdrop_group = nullptr;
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
    const std::vector<GpuMatParams>& mat_params() const noexcept {
        return mat_params_;
    }
    const std::vector<GpuMatShape>& mat_shapes() const noexcept {
        return mat_shapes_;
    }
    // Scratch textures held open during encoding (layers, material
    // captures and blur-chain levels); the caller returns them to the pool
    // after the encoder is finished and the submission is queued.
    std::vector<TexturePool::Entry> take_used_layers() {
        std::vector<TexturePool::Entry> used = std::move(layers_in_use_);
        used.insert(used.end(),
                    std::make_move_iterator(scratch_in_use_.begin()),
                    std::make_move_iterator(scratch_in_use_.end()));
        scratch_in_use_.clear();
        return used;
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
    // Instanced quad range: N parameter records [first, first + count)
    // rendered as one draw call.
    void draw_quads(const Rect& scissor, WGPURenderPipeline pipeline,
                    WGPUBindGroup source_group, std::uint32_t first,
                    std::uint32_t count);
    [[nodiscard]] Result<void> encode_text(const PlanDraw& draw);
    void set_quad(GpuDrawParams& p, float x0, float y0, float x1, float y1);
    void set_quad_corners(GpuDrawParams& p, const Point& top_left,
                          const Point& top_right, const Point& bottom_left,
                          const Point& bottom_right);
    void set_extent(GpuDrawParams& p);

    [[nodiscard]] Result<const MaskEntry*> ensure_mask(const PlanDraw& draw);
    [[nodiscard]] Result<MaskEntry> rasterize_mask(const MaskKey& key);

    // Material route: one frost/glass/(shadowed solid) draw or one explicit
    // material group rendered as a single pass over the blurred backdrop
    // capture.
    struct MaterialDraw {
        const PlanDraw* draw;
        std::size_t shape_start; // index into mat_shapes_
    };
    [[nodiscard]] Result<void> encode_material_pass(
        WGPUCommandEncoder encoder, const std::vector<MaterialDraw>& draws,
        float merge_distance_px);
    [[nodiscard]] TexturePool::Entry acquire_scratch(
        const PixelSize& extent, const char* label);
    void full_quad(GpuDrawParams& p, const PixelSize& extent);

    Inputs inputs_;
    std::vector<GpuDrawParams> params_;
    std::vector<GpuMatParams> mat_params_;
    std::vector<GpuMatShape> mat_shapes_;
    std::vector<TexturePool::Entry> layers_in_use_;
    // Blur-chain and capture scratch of the material passes: kept alive
    // until the submission is queued, then returned to the pool.
    std::vector<TexturePool::Entry> scratch_in_use_;
    // Blur-chain bind groups, held until the encoder is destroyed after
    // the submission is queued.
    std::vector<BindGroupHandle> scratch_groups_;
    std::vector<BindGroupHandle> layer_groups_;
    WGPURenderPassEncoder scene_pass_ = nullptr;
    std::uint32_t render_passes_ = 0;
    std::uint32_t draw_calls_ = 0;
    std::uint32_t uploads_ = 0;
};

} // namespace fluido::graphics::dawn_backend
