// Port of the GPU side of gpu/mod.rs on Dawn's native WebGPU C API: the
// shared device, the pipelines, the per-pass backdrop blur chain, the
// half-resolution insides, backdrop measurements, timestamp timing and the
// frame render. The pass planning and damage tracking this builds on live in
// gpu_planner.hpp.
//
// The five WGSL shaders are the reference's, byte-identical, embedded by the
// build. Blocking calls use the instance's timed wait, the equivalent of the
// reference's pollster.

#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <unordered_map>
#include <vector>

#include <webgpu/webgpu.h>

#include "rendering/draw_data.hpp"
#include "rendering/gpu_planner.hpp"

#include <fluido/context.hpp>
#include <fluido/text.hpp>

namespace fluido {

/// Device and queue, shared by all windows.
class Gpu {
  public:
    Gpu() = default;
    ~Gpu();
    Gpu(Gpu&& other) noexcept;
    Gpu& operator=(Gpu&& other) noexcept;
    Gpu(const Gpu&) = delete;
    Gpu& operator=(const Gpu&) = delete;

    /// The instance. Kept for as long as the device and its surfaces live.
    static Gpu make_instance();

    /// Requests an adapter and device, preferring one that can draw to
    /// `surface`. `low_power` asks for the integrated GPU. Returns an error
    /// message when no adapter or device could be created.
    std::expected<void, std::string> request_device(WGPUSurface surface, bool low_power);

    /// Name and backend of the adapter, for diagnostics.
    std::string describe() const;

    /// The GPU clock period the timestamps are counted in, in nanoseconds.
    /// Dawn's C API does not expose the native period; the common one
    /// nanosecond is used, which is what Vulkan, lavapipe and most drivers
    /// report.
    float timestamp_period() const { return 1.0f; }

    WGPUInstance instance = nullptr;
    WGPUAdapter adapter = nullptr;
    WGPUDevice device = nullptr;
    WGPUQueue queue = nullptr;

  private:
    void release();
};

/// Draws `DrawData` frames into a scene texture and presents them to a
/// target. Keeps the persistent scene, the per-pass backdrops and every
/// buffer from frame to frame.
class Renderer {
  public:
    Renderer(const Gpu& gpu, WGPUTextureFormat output_format);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /// Upload an RGBA8 image (not premultiplied) with mip levels.
    ImageId add_image(std::uint32_t w, std::uint32_t h, const std::uint8_t* rgba);
    void remove_image(ImageId id);

    /// Uploads new glyphs, and follows the atlas when it grew or was emptied.
    void upload_atlas(TextEngine& text);

    /// Collect finished backdrop measurements: (key, mean, deviation).
    const std::vector<std::tuple<std::uint64_t, float, float>>& poll_stats();
    /// Measurements are still in flight.
    bool stats_pending() const;

    /// Draws every frame in full when `on`, as `FLUIDO_FULL_REDRAW=1` does,
    /// so frame timings measure the whole window.
    void set_full_redraw(bool on);
    /// Draws the inside of large blurred glass at half resolution when `on`,
    /// the default.
    void set_half_resolution(bool on);
    /// Sets how far glass may be simplified to keep up.
    void set_quality(Quality quality);

    /// Draws one frame of `data` into `target`, `w` by `h` pixels.
    void render(const DrawData& data, WGPUTextureView target, std::uint32_t w, std::uint32_t h);

    /// What the renderer did in the last frame.
    FrameStats frame_stats;

  private:
    struct Growable {
        WGPUBuffer buffer = nullptr;
        const char* label = "";

        /// Returns true when the buffer was reallocated.
        bool write(WGPUDevice device, WGPUQueue queue, const void* data, std::size_t bytes);
    };

    struct Readback {
        WGPUBuffer buffer = nullptr;
        std::vector<std::uint64_t> keys;
        /// 0 free, 1 pending, 2 ready, 3 failed
        std::uint8_t state = 0;
    };

    struct Timing {
        WGPUQuerySet set = nullptr;
        WGPUBuffer resolve = nullptr;
        WGPUBuffer read = nullptr;
        std::uint8_t state = 0;
        float period = 1.0f;
        /// Whether the timed frame redrew enough of the window to judge the
        /// quality step by.
        bool large = false;
    };

    struct Level {
        WGPUTexture backdrop = nullptr;
        std::vector<WGPUTextureView> mip_views;
        std::vector<WGPUBindGroup> mip_groups;
        WGPUBindGroup glass_group = nullptr;
        WGPUBindGroup stats_group = nullptr;
    };

    struct Targets {
        std::uint32_t w = 0;
        std::uint32_t h = 0;
        std::uint32_t tex_w = 0;
        std::uint32_t tex_h = 0;
        WGPUTexture scene = nullptr;
        WGPUTextureView scene_view = nullptr;
        WGPUBindGroup present_group = nullptr;
        /// The inside of large blurred glass, at half resolution. Glass of
        /// one pass never overlaps, and each pass draws its own before it is
        /// read, so every pass shares it.
        WGPUTexture half = nullptr;
        WGPUTextureView half_view = nullptr;
        /// `half_view` bound as an image of the shape pipeline.
        WGPUBindGroup half_group = nullptr;
        /// The backdrop of each pass with glass, by pass.
        std::vector<std::optional<Level>> levels;
    };

    // Resource construction, from Renderer::new in the reference.
    WGPUBindGroupLayout make_layout(const char* label, const WGPUBindGroupLayoutEntry* entries, std::size_t count);
    WGPURenderPipeline make_pipe(
        const char* label, WGPUPipelineLayout layout, WGPUShaderModule module,
        const char* vs, const char* fs, WGPUPrimitiveTopology topo,
        WGPUTextureFormat format, const WGPUBlendState* blend, WGPUColorWriteMask write_mask);
    WGPUBindGroup group4(
        WGPUBindGroupLayout layout, WGPUBuffer globals, const Growable& masks,
        const WGPUSampler* sampler, const Growable* const* rest, std::size_t rest_count);
    WGPUBindGroup atlas_group(WGPUBindGroupLayout layout, WGPUTexture atlas, WGPUTexture sprites);
    WGPUBindGroup blur_group(WGPUTextureView view);
    void ensure_targets(std::uint32_t w, std::uint32_t h);
    void ensure_level(std::size_t pass);
    void grow_atlas(std::uint32_t size);
    void write_texture(
        WGPUTexture t, std::uint32_t mip, std::uint32_t x, std::uint32_t y,
        std::uint32_t w, std::uint32_t h, std::uint32_t bpp, const void* data);
    std::uint32_t quality_step() const;

    WGPUDevice device_ = nullptr;
    WGPUQueue queue_ = nullptr;
    WGPUInstance instance_ = nullptr;
    WGPURenderPipeline shape_pipe_ = nullptr;
    WGPURenderPipeline glass_pipe_ = nullptr;
    WGPURenderPipeline half_pipe_ = nullptr;
    WGPURenderPipeline blur_pipe_ = nullptr;
    WGPURenderPipeline present_pipe_ = nullptr;
    WGPUComputePipeline stats_pipe_ = nullptr;
    WGPUBindGroupLayout shape_layout_ = nullptr;
    WGPUBindGroupLayout glass_layout_ = nullptr;
    WGPUBindGroupLayout backdrop_layout_ = nullptr;
    WGPUBindGroupLayout blur_layout_ = nullptr;
    WGPUBindGroupLayout image_layout_ = nullptr;
    WGPUBindGroupLayout stats_layout_ = nullptr;
    WGPUBindGroupLayout atlas_layout_ = nullptr;
    WGPUSampler sampler_ = nullptr;
    WGPUBuffer globals_ = nullptr;
    Growable shapes_;
    Growable glasses_;
    Growable gshapes_;
    Growable masks_;
    WGPUBindGroup shape_group_ = nullptr;
    WGPUBindGroup glass_group_ = nullptr;
    WGPUTexture atlas_ = nullptr;
    std::uint32_t atlas_size_ = 0;
    WGPUTexture sprites_ = nullptr;
    WGPUBindGroup atlas_group_ = nullptr;
    struct ImageEntry {
        WGPUTexture texture;
        WGPUBindGroup group;
    };
    std::unordered_map<std::uint32_t, ImageEntry> images_;
    std::uint32_t next_image_ = 0;
    std::optional<Targets> targets_;
    WGPUBuffer probes_ = nullptr;
    WGPUBuffer stats_ = nullptr;
    WGPUBuffer infos_ = nullptr;
    Readback readbacks_[3];
    std::optional<Timing> timing_;
    gpu::Grid grid_;
    gpu::Damage damage_;
    bool full_redraw_ = false;
    /// Draws the inside of large blurred glass at half resolution.
    bool half_ = true;
    /// The quality asked for, and the automatic step.
    Quality quality_ = Quality::Auto;
    gpu::AutoQuality auto_;
    /// The glass of the frame with the insides chosen for half resolution.
    std::vector<GlassInst> glass_scratch_;
    /// For each glass element, the shape that composites its inside, or
    /// `u32::MAX`.
    std::vector<std::uint32_t> half_shapes_;
    /// Lists of the last frame, kept so a frame allocates nothing.
    gpu::Plan plan_;
    struct Scratch {
        /// The captures of every pass, and where each pass's start and end.
        std::vector<gpu::Capture> captures;
        std::vector<std::pair<std::size_t, std::size_t>> capture_ranges;
        std::vector<gpu::Capture> caps;
        std::vector<std::uint32_t> lods;
        std::vector<std::uint32_t> probe_list;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> probe_ranges;
        std::vector<std::array<float, 4>> rects;
        std::vector<std::uint8_t> infos;
        std::vector<std::array<std::uint32_t, 5>> copied;
    } scratch_;
    std::vector<std::tuple<std::uint64_t, float, float>> stats_out_;
};

}  // namespace fluido
