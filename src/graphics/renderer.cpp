// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/graphics/renderer.hpp>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "damage_region.hpp"
#include "scene.hpp"

#include "dawn/device.hpp"
#include "dawn/handles.hpp"
#include "dawn/images.hpp"
#include "dawn/pass_encoder.hpp"
#include "dawn/pipelines.hpp"
#include "dawn/readback.hpp"
#include "dawn/target.hpp"
#include "dawn/texture_pool.hpp"
#include "dawn/backend_seam.hpp"

namespace fluido {

// Namespace alias of the graphics backend, referenced unqualified
// throughout this implementation unit.
namespace dawn_backend = graphics::dawn_backend;

namespace {

using dawn_backend::sv;

struct SurfaceGpuState {
    SurfaceSceneState scene;
    dawn_backend::TexturePool::Entry scene_texture;
    dawn_backend::BindGroupHandle scene_source_group;
};

} // namespace

struct RenderTarget::Impl {
    dawn_backend::TextureHandle texture;
    dawn_backend::TextureViewHandle view;
    TargetMetadata metadata{};
    // The renderer that created the lease; a target of one renderer is
    // rejected by every other one.
    void* owner = nullptr;
    std::uint64_t last_used_submission = 0;
    // A borrowed (native presentation) target never releases the texture
    // and cannot be read back; the session's acquire/present pair owns it.
    bool borrowed = false;
    WGPUTexture borrowed_texture = nullptr;
};

RenderTarget::RenderTarget() = default;
RenderTarget::RenderTarget(RenderTarget&&) noexcept = default;
RenderTarget& RenderTarget::operator=(RenderTarget&&) noexcept = default;
RenderTarget::~RenderTarget() = default;

const TargetMetadata& RenderTarget::metadata() const noexcept {
    static const TargetMetadata kInvalid{};
    return impl_ ? impl_->metadata : kInvalid;
}

Renderer::Renderer() = default;

struct Renderer::Impl {
    dawn_backend::DeviceContext gpu;
    dawn_backend::Pipelines pipelines;
    std::string adapter_description;
    dawn_backend::TexturePool pool;
    dawn_backend::ImageRegistry images;
    dawn_backend::MaskCache masks;
    dawn_backend::GlyphAtlas glyph_atlas;

    dawn_backend::BufferHandle params_buffer;
    dawn_backend::BindGroupHandle params_group;
    std::uint64_t params_capacity_bytes = 0;

    // Material records of the material passes (grown like the draw
    // parameter buffer) and the 1x1 texture shadow-only solids sample.
    dawn_backend::BufferHandle mat_params_buffer;
    dawn_backend::BufferHandle mat_shapes_buffer;
    dawn_backend::BindGroupHandle materials_group;
    std::uint64_t mat_params_capacity_bytes = 0;
    std::uint64_t mat_shapes_capacity_bytes = 0;
    dawn_backend::TextureHandle dummy_texture;
    dawn_backend::TextureViewHandle dummy_view;

    // Error-scope stack depth pushed by renders and drained at the explicit
    // blocking points (readback, teardown); the pop outcome of every
    // rendered frame is checked there.
    int open_error_scopes = 0;

    std::unordered_map<SurfaceId, SurfaceGpuState> surfaces;
    std::uint64_t next_submission_token = 1;
};

Result<std::unique_ptr<Renderer>> Renderer::create() {
    std::unique_ptr<Renderer> renderer(new Renderer());
    renderer->impl_ = std::make_unique<Impl>();
    Impl& impl = *renderer->impl_;

    const dawn_backend::DeviceRequestOutcome device =
        impl.gpu.request_device();
    if (!device.failure.empty()) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "Renderer::create: " + device.failure));
    }
    impl.adapter_description = device.adapter_description;

    std::string pipeline_failure;
    if (!impl.pipelines.initialize(impl.gpu.instance(), impl.gpu.device(),
                                    WGPUTextureFormat_RGBA16Float,
                                    pipeline_failure)) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure,
            "Renderer::create: " + pipeline_failure));
    }
    // The 1x1 texture shadow-only solid materials sample in place of a
    // backdrop (their pass never reads the scene).
    {
        WGPUTextureDescriptor desc{};
        desc.label = sv("material-dummy");
        desc.usage = WGPUTextureUsage_TextureBinding;
        desc.dimension = WGPUTextureDimension_2D;
        desc.size = {1, 1, 1};
        desc.format = WGPUTextureFormat_RGBA16Float;
        desc.mipLevelCount = 1;
        desc.sampleCount = 1;
        impl.dummy_texture = dawn_backend::TextureHandle(
            wgpuDeviceCreateTexture(impl.gpu.device(), &desc));
        if (impl.dummy_texture) {
            impl.dummy_view = dawn_backend::TextureViewHandle(
                wgpuTextureCreateView(impl.dummy_texture.get(), nullptr));
        }
        if (!impl.dummy_texture || !impl.dummy_view) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "Renderer::create: material dummy texture failed"));
        }
    }
    return renderer;
}

Renderer::~Renderer() {
    if (impl_ == nullptr) {
        return;
    }
    // Drain the error scopes of frames not checked at a readback; their
    // outcome is reported to the log, and every owned device resource is
    // then released by member destruction.
    drain_error_scopes(/*log_only=*/true);
}

std::uint32_t Renderer::device_generation() const noexcept {
    return impl_ ? impl_->gpu.generation() : 0;
}

namespace {

// Builds the scene texture of one surface extent.
dawn_backend::TexturePool::Entry make_scene_texture(
    WGPUDevice device, const PixelSize& extent) {
    dawn_backend::TexturePool::Entry entry;
    WGPUTextureDescriptor desc{};
    desc.label = sv("scene");
    desc.usage = WGPUTextureUsage_RenderAttachment |
                 WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc;
    desc.dimension = WGPUTextureDimension_2D;
    desc.size = {extent.width, extent.height, 1};
    desc.format = WGPUTextureFormat_RGBA16Float;
    desc.mipLevelCount = 1;
    desc.sampleCount = 1;
    entry.texture =
        dawn_backend::TextureHandle(wgpuDeviceCreateTexture(device, &desc));
    if (entry.texture) {
        entry.view = dawn_backend::TextureViewHandle(
            wgpuTextureCreateView(entry.texture.get(), nullptr));
        entry.extent = extent;
    }
    return entry;
}

} // namespace

Result<RenderTarget> Renderer::create_target(
    const TargetDescriptor& descriptor) {
    if (impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "Renderer is not initialized"));
    }
    if (descriptor.extent.width == 0 || descriptor.extent.height == 0) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "create_target: extent must be nonempty"));
    }
    Result<dawn_backend::TargetImpl> created =
        dawn_backend::create_target_impl(impl_->gpu.device(), descriptor,
                                          impl_->gpu.generation());
    if (!created.has_value()) {
        return std::unexpected(created.error());
    }
    RenderTarget target;
    target.impl_ = std::make_unique<RenderTarget::Impl>();
    target.impl_->texture = std::move(created->texture);
    target.impl_->view = std::move(created->view);
    target.impl_->metadata = created->metadata;
    target.impl_->owner = this;
    return target;
}

Result<Image> Renderer::create_image(const ImagePixels& pixels) {
    if (impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "Renderer is not initialized"));
    }
    const Result<Image> image = impl_->images.create(
        impl_->gpu.device(), impl_->gpu.queue(), pixels);
    if (!image.has_value()) {
        return std::unexpected(image.error());
    }
    // The source bind group of the image is created with the renderer's
    // sampler; the registry keeps it with the texture.
    if (dawn_backend::ImageRegistry::Stored* stored =
            impl_->images.find_mutable(image.value().id())) {
        stored->group = impl_->pipelines.make_source_group(
            impl_->gpu.device(), stored->view.get(),
            impl_->pipelines.linear_sampler());
        if (!stored->group) {
            // The just-created handle is alive, so the release cannot fail;
            // the texture retires at the next drain.
            (void)impl_->images.release(image.value());
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "create_image: source bind group creation failed"));
        }
    }
    return image;
}

Result<void> Renderer::release_image(const Image& image) {
    if (impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "Renderer is not initialized"));
    }
    const Result<void> released = impl_->images.release(image);
    if (!released.has_value()) {
        return std::unexpected(released.error());
    }
    return {};
}

namespace {

bool frame_has_text(const RenderFrame& frame) noexcept {
    for (const DisplayList::Command& command :
         frame.display_list().commands()) {
        if (command.kind == DisplayList::Kind::Draw &&
            command.draw.form == DisplayList::Draw::Form::Text) {
            return true;
        }
    }
    return false;
}

} // namespace

// The full render path of one frame; the optional external backdrop pair
// is nonnull only in the composited embedding mode (the authorized imported
// surface seeds the scene's base, ARCHITECTURE.txt section 7.2).
Result<Submission> detail::RendererBackendSeam::render_path(
    Renderer& self, const RenderFrame& frame, RenderTarget& target,
    const RenderOptions& options, WGPUTextureView backdrop_view,
    WGPUBindGroup backdrop_group) {
    Renderer::Impl& impl = *self.impl_;
    if (!frame.is_valid() || !target.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "render: the frame and the target must be valid"));
    }
    if (impl.gpu.has_pending_validation_error()) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure,
            "render: a previous submission failed validation: " +
                impl.gpu.validation_error()));
    }
    const TargetMetadata& metadata = target.metadata();
    if (target.impl_->owner != &self) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "render: the target lease belongs to another renderer"));
    }
    if (metadata.device_generation != impl.gpu.generation()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "render: the target belongs to another device generation"));
    }
    if (metadata.extent != frame.pixel_size()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "render: target extent does not match the frame"));
    }
    // The text lease is required the moment a text draw exists; the
    // painter enforces it at finish and the renderer re-checks its own
    // contract before encoding.
    if (frame.text_system() == nullptr && frame_has_text(frame)) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "render: the frame carries text draws without a TextSystem "
            "lease"));
    }

    // Validate every image the frame references before any GPU work.
    {
        const DisplayList& list = frame.display_list();
        for (const DisplayList::Command& command : list.commands()) {
            if (command.kind != DisplayList::Kind::Draw ||
                command.draw.form != DisplayList::Draw::Form::Image) {
                continue;
            }
            dawn_backend::ImageRegistry::Stored* stored =
                impl.images.find_mutable(command.draw.image);
            if (stored == nullptr || stored->retired) {
                return std::unexpected(Error(
                    ErrorCode::InvalidHandle,
                    impl.images.missing_image_message(
                        command.draw.image)));
            }
            stored->last_used_submission = impl.next_submission_token;
        }
    }

    SurfaceGpuState& surface =
        impl.surfaces[frame.surface()];
    const bool scene_missing = !surface.scene_texture.texture ||
                               surface.scene_texture.extent !=
                                   frame.pixel_size();
    if (scene_missing) {
        surface.scene_texture =
            make_scene_texture(impl.gpu.device(), frame.pixel_size());
        if (!surface.scene_texture.texture) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure, "render: scene texture creation failed"));
        }
        surface.scene_source_group = impl.pipelines.make_source_group(
            impl.gpu.device(), surface.scene_texture.view.get(),
            impl.pipelines.linear_sampler());
        if (!surface.scene_source_group) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "render: scene bind group creation failed"));
        }
        surface.scene.has_last = false;
    }

    // Effective damage: declared full, or the scene diff of the frame.
    const DamageRegion damage =
        frame.full_damage()
            ? [&] {
                  DamageRegion full;
                  full.mark_full();
                  return full;
              }()
            : compute_scene_damage(surface.scene, frame);
    const bool full_damage = damage.is_full();
    const Rect damage_bounds =
        damage.bounding_rect(frame.pixel_size());

    const Result<RenderPlan> plan_result = build_render_plan(frame);
    if (!plan_result.has_value()) {
        return std::unexpected(plan_result.error());
    }
    const RenderPlan& plan = plan_result.value();

    // Ensure the parameter buffer covers this frame's draws, including
    // the glyph records its text draws append.
    const std::uint64_t needed_bytes =
        (std::uint64_t(plan.draw_count) +
         std::uint64_t(plan.text_glyph_count) + 16ull) *
        std::uint64_t(sizeof(dawn_backend::GpuDrawParams));
    if (needed_bytes > impl.params_capacity_bytes) {
        std::uint64_t capacity = impl.params_capacity_bytes;
        while (capacity < needed_bytes) {
            capacity = capacity == 0 ? 4096 : capacity * 2;
        }
        WGPUBufferDescriptor desc{};
        desc.label = sv("draw-params");
        desc.size = capacity;
        desc.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
        impl.params_buffer = dawn_backend::BufferHandle(
            wgpuDeviceCreateBuffer(impl.gpu.device(), &desc));
        if (!impl.params_buffer) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "render: parameter buffer creation failed"));
        }
        impl.params_group = impl.pipelines.make_params_group(
            impl.gpu.device(), impl.params_buffer.get());
        if (!impl.params_group) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "render: parameter bind group creation failed"));
        }
        impl.params_capacity_bytes = capacity;
    }

    wgpuDevicePushErrorScope(impl.gpu.device(), WGPUErrorFilter_Validation);
    ++impl.open_error_scopes;

    WGPUCommandEncoder encoder = nullptr;
    {
        WGPUCommandEncoderDescriptor desc{};
        desc.label = sv("frame");
        encoder = wgpuDeviceCreateCommandEncoder(impl.gpu.device(), &desc);
        if (encoder == nullptr) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "render: command encoder creation failed"));
        }
    }

    dawn_backend::PassEncoder::Inputs inputs;
    inputs.device = impl.gpu.device();
    inputs.queue = impl.gpu.queue();
    inputs.pipelines = &impl.pipelines;
    inputs.params_group = impl.params_group.get();
    inputs.plan = &plan;
    inputs.extent = frame.pixel_size();
    inputs.damage_bounds = damage_bounds;
    inputs.full_damage = full_damage;
    inputs.scene_view = surface.scene_texture.view.get();
    inputs.scene_source_group = surface.scene_source_group.get();
    inputs.target_view = target.impl_->view.get();
    inputs.images = &impl.images;
    inputs.masks = &impl.masks;
    inputs.pool = &impl.pool;
    inputs.text = frame.text_system();
    inputs.glyph_atlas = &impl.glyph_atlas;
    inputs.dummy_view = impl.dummy_view.get();
    // Opaque targets seed the material backdrop with the render
    // background; transparent targets sample the raw scene (the tint
    // fallback covers the missing content).
    inputs.backdrop_seed = metadata.alpha == TargetAlpha::Opaque
                               ? options.background
                               : Color::from_linear(0.0F, 0.0F, 0.0F, 0.0F);
    inputs.scale = frame.scale().value;
    // The authorized external backdrop of the composited embedding mode
    // (null pair in every isolated mode).
    inputs.external_backdrop = backdrop_view;
    inputs.external_backdrop_group = backdrop_group;

    // Material record storage: grown like the draw parameter buffer.
    {
        const auto ensure = [&impl](dawn_backend::BufferHandle& buffer,
                                    std::uint64_t& capacity,
                                    std::uint64_t needed,
                                    const char* label) {
            if (capacity >= needed && buffer) {
                return true;
            }
            std::uint64_t grown = capacity == 0 ? 4096 : capacity;
            while (grown < needed) {
                grown *= 2;
            }
            WGPUBufferDescriptor desc{};
            desc.label = sv(label);
            desc.size = grown;
            desc.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
            buffer = dawn_backend::BufferHandle(
                wgpuDeviceCreateBuffer(impl.gpu.device(), &desc));
            if (!buffer) {
                return false;
            }
            capacity = grown;
            return true;
        };
        // Sized from the plan before encoding: the material pass appends
        // exactly one parameter and one shape record per material draw.
        const std::uint64_t needed_params =
            (std::uint64_t(plan.material_draw_count) + 1) *
            std::uint64_t(sizeof(dawn_backend::GpuMatParams));
        const std::uint64_t needed_shapes =
            (std::uint64_t(plan.material_draw_count) + 1) *
            std::uint64_t(sizeof(dawn_backend::GpuMatShape));
        if (!ensure(impl.mat_params_buffer, impl.mat_params_capacity_bytes,
                   needed_params, "mat-params") ||
            !ensure(impl.mat_shapes_buffer, impl.mat_shapes_capacity_bytes,
                    needed_shapes, "mat-shapes")) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "render: material record buffer creation failed"));
        }
        impl.materials_group = impl.pipelines.make_materials_group(
            impl.gpu.device(), impl.mat_params_buffer.get(),
            impl.mat_shapes_buffer.get());
        if (!impl.materials_group) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "render: material bind group creation failed"));
        }
    }
    inputs.materials_group = impl.materials_group.get();

    dawn_backend::PassEncoder pass(inputs);
    const Result<void> encoded = pass.encode(encoder, target, options);
    if (!encoded.has_value()) {
        wgpuCommandEncoderRelease(encoder);
        return std::unexpected(encoded.error());
    }
    if (!pass.params().empty()) {
        wgpuQueueWriteBuffer(impl.gpu.queue(), impl.params_buffer.get(), 0,
                             pass.params().data(),
                             pass.params().size() *
                                 sizeof(dawn_backend::GpuDrawParams));
    }
    if (!pass.mat_params().empty()) {
        wgpuQueueWriteBuffer(impl.gpu.queue(), impl.mat_params_buffer.get(),
                             0, pass.mat_params().data(),
                             pass.mat_params().size() *
                                 sizeof(dawn_backend::GpuMatParams));
    }
    if (!pass.mat_shapes().empty()) {
        wgpuQueueWriteBuffer(impl.gpu.queue(), impl.mat_shapes_buffer.get(),
                             0, pass.mat_shapes().data(),
                             pass.mat_shapes().size() *
                                 sizeof(dawn_backend::GpuMatShape));
    }

    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
    if (commands == nullptr) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure, "render: command encoding failed"));
    }
    wgpuQueueSubmit(impl.gpu.queue(), 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);

    // Layer scratch textures return to the pool after the submission.
    for (dawn_backend::TexturePool::Entry& layer : pass.take_used_layers()) {
        impl.pool.release(std::move(layer));
    }

    // The scene state advances only on a submitted frame.
    surface.scene.last_list = frame.display_list();
    surface.scene.extent = frame.pixel_size();
    surface.scene.last_scale = frame.scale();
    surface.scene.has_last = true;
    if (target.impl_ != nullptr) {
        target.impl_->last_used_submission = impl.next_submission_token;
    }

    Submission submission;
    submission.token_ = impl.next_submission_token++;
    submission.stats_.damaged_pixels = full_damage
                                            ? frame.pixel_size().pixels()
                                            : damage.pixel_count(
                                                  frame.pixel_size());
    submission.stats_.render_passes = pass.render_passes();
    submission.stats_.uploads = pass.uploads();
    submission.stats_.draws = pass.draw_calls();
    return submission;
}

Result<Submission> detail::RendererBackendSeam::render_isolated(
    Renderer& self, const RenderFrame& frame, RenderTarget& target,
    const RenderOptions& options) {
    return render_path(self, frame, target, options, nullptr, nullptr);
}

Result<Submission> Renderer::render(const RenderFrame& frame,
                                    RenderTarget& target,
                                    const RenderOptions& options) {
    if (impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "Renderer is not initialized"));
    }
    return detail::RendererBackendSeam::render_isolated(*this, frame, target,
                                                         options);
}

Result<CapturedImage> Renderer::read_pixels(const RenderTarget& target) {
    if (impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "Renderer is not initialized"));
    }
    if (!target.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "read_pixels: the target must be valid"));
    }
    if (target.impl_->borrowed) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "read_pixels: a borrowed native presentation target cannot "
            "be read back; capture the headless target instead"));
    }
    Impl& impl = *impl_;
    // Drain the error scopes of the frames since the last drain; the
    // blocking wait is the explicit readback contract.
    const Result<void> validation = drain_error_scopes(false);
    if (!validation.has_value()) {
        return std::unexpected(validation.error());
    }
    const dawn_backend::ReadbackOutcome outcome =
        dawn_backend::read_target_pixels(
            impl.gpu.instance(), impl.gpu.device(), impl.gpu.queue(),
            target.impl_->texture.get(), target.impl_->metadata);
    if (!outcome.ok) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure, "read_pixels: " + outcome.failure));
    }
    CapturedImage captured;
    captured.size = target.impl_->metadata.extent;
    captured.format = target.impl_->metadata.format;
    captured.alpha = target.impl_->metadata.alpha;
    captured.data = std::move(outcome.bytes);
    return captured;
}

Result<LuminanceStatistics> Renderer::read_luminance(
    const RenderTarget& target, const Rect& roi) {
    if (impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "Renderer is not initialized"));
    }
    if (!target.is_valid()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "read_luminance: the target must be valid"));
    }
    const TargetMetadata& metadata = target.metadata();
    if (target.impl_->owner != this) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "read_luminance: the target lease belongs to another renderer"));
    }
    if (metadata.device_generation != impl_->gpu.generation()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "read_luminance: the target belongs to another device generation"));
    }
    const Rect region = roi.intersection(Rect{
        Point{0.0F, 0.0F},
        Size{float(metadata.extent.width), float(metadata.extent.height)}});
    if (region.is_empty()) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "read_luminance: the region must intersect the target"));
    }
    // The blocking debug contract of read_pixels: the error scopes of the
    // frames since the last drain are checked here.
    const Result<void> validation = drain_error_scopes(false);
    if (!validation.has_value()) {
        return std::unexpected(validation.error());
    }
    const dawn_backend::LuminanceOutcome outcome =
        dawn_backend::measure_target_luminance(
            impl_->gpu.instance(), impl_->gpu.device(), impl_->gpu.queue(),
            impl_->pipelines, target.impl_->view.get(), region,
            metadata.extent);
    if (!outcome.ok) {
        return std::unexpected(Error(
            ErrorCode::GpuFailure,
            "read_luminance: " + outcome.failure));
    }
    return LuminanceStatistics{outcome.mean, outcome.deviation};
}

Result<void> Renderer::drain_error_scopes(bool log_only) {
    Impl& impl = *impl_;
    while (impl.open_error_scopes > 0) {
        struct Outcome {
            bool called = false;
            bool ok = true;
            char message[512]{};
        } outcome;
        auto on_pop = [](WGPUPopErrorScopeStatus status, WGPUErrorType type,
                         WGPUStringView message, void* userdata1, void*) {
            auto* out = static_cast<Outcome*>(userdata1);
            out->called = true;
            out->ok = status == WGPUPopErrorScopeStatus_Success &&
                      type == WGPUErrorType_NoError;
            if (!out->ok && message.data != nullptr) {
                const std::size_t n =
                    message.length < sizeof(out->message) - 1
                        ? std::size_t(message.length)
                        : sizeof(out->message) - 1;
                std::memcpy(out->message, message.data, n);
                out->message[n] = '\0';
            }
        };
        WGPUPopErrorScopeCallbackInfo pop_info{};
        pop_info.mode = WGPUCallbackMode_WaitAnyOnly;
        pop_info.callback = on_pop;
        pop_info.userdata1 = &outcome;
        const WGPUFuture future =
            wgpuDevicePopErrorScope(impl.gpu.device(), pop_info);
        impl.gpu.wait_future(future);
        --impl.open_error_scopes;
        if (outcome.called && !outcome.ok) {
            const std::string message = outcome.message[0] != '\0'
                                            ? std::string(outcome.message)
                                            : "validation error";
            impl.gpu.record_validation(false, message.c_str());
            if (log_only) {
                std::fprintf(stderr, "fluido renderer teardown: %s\n",
                             message.c_str());
                return {};
            }
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "read_pixels: the submitted render failed validation: " +
                    message));
        }
        if (!outcome.called) {
            return std::unexpected(Error(
                ErrorCode::GpuFailure,
                "read_pixels: error scope outcome did not arrive"));
        }
    }
    // The drained scopes cover every submitted frame: retired images whose
    // last use is among them can be destroyed now.
    impl.images.destroy_retired(impl.next_submission_token > 0
                                    ? impl.next_submission_token - 1
                                    : 0);
    impl.glyph_atlas.advance_completed(
        impl.next_submission_token > 0 ? impl.next_submission_token - 1
                                        : 0);
    return {};
}

// --- The private backend seam (detail::RendererBackendSeam) -----------------
//
// The opt-in embedding route and the native presentation factory reach
// the renderer's device context through exactly these functions; the class
// is declared opaque in the public header and defined in
// src/graphics/dawn/backend_seam.hpp.

dawn_backend::AdoptionOutcome detail::RendererBackendSeam::create_renderer_adopted(
    WGPUInstance instance, WGPUAdapter adapter, WGPUDevice device,
    WGPUQueue queue) {
    dawn_backend::AdoptionOutcome outcome;
    std::unique_ptr<Renderer> renderer(new Renderer());
    renderer->impl_ = std::make_unique<Renderer::Impl>();
    const dawn_backend::DeviceRequestOutcome adopted =
        renderer->impl_->gpu.adopt(instance, adapter, device, queue);
    if (!adopted.failure.empty()) {
        outcome.renderer = std::unexpected(Error(
            ErrorCode::NativeFailure,
            "Renderer adoption: " + adopted.failure));
        return outcome;
    }
    renderer->impl_->adapter_description = adopted.adapter_description;

    std::string pipeline_failure;
    if (!renderer->impl_->pipelines.initialize(
            renderer->impl_->gpu.instance(), renderer->impl_->gpu.device(),
            WGPUTextureFormat_RGBA16Float, pipeline_failure)) {
        outcome.renderer = std::unexpected(Error(
            ErrorCode::GpuFailure,
            "Renderer adoption: " + pipeline_failure));
        return outcome;
    }
    // The 1x1 texture shadow-only solid materials sample in place of a
    // backdrop, exactly as the ordinary create() path.
    WGPUTextureDescriptor desc{};
    desc.label = dawn_backend::sv("material-dummy");
    desc.usage = WGPUTextureUsage_TextureBinding;
    desc.dimension = WGPUTextureDimension_2D;
    desc.size = {1, 1, 1};
    desc.format = WGPUTextureFormat_RGBA16Float;
    desc.mipLevelCount = 1;
    desc.sampleCount = 1;
    Renderer::Impl& impl = *renderer->impl_;
    impl.dummy_texture = dawn_backend::TextureHandle(
        wgpuDeviceCreateTexture(impl.gpu.device(), &desc));
    if (impl.dummy_texture) {
        impl.dummy_view = dawn_backend::TextureViewHandle(
            wgpuTextureCreateView(impl.dummy_texture.get(), nullptr));
    }
    if (!impl.dummy_texture || !impl.dummy_view) {
        outcome.renderer = std::unexpected(Error(
            ErrorCode::GpuFailure,
            "Renderer adoption: material dummy texture failed"));
        return outcome;
    }
    outcome.renderer = std::move(renderer);
    return outcome;
}

WGPUInstance detail::RendererBackendSeam::instance_of(Renderer& renderer) {
    return renderer.impl_->gpu.instance();
}

WGPUAdapter detail::RendererBackendSeam::adapter_of(Renderer& renderer) {
    return renderer.impl_->gpu.adapter();
}

WGPUDevice detail::RendererBackendSeam::device_of(Renderer& renderer) {
    return renderer.impl_->gpu.device();
}

WGPUQueue detail::RendererBackendSeam::queue_of(Renderer& renderer) {
    return renderer.impl_->gpu.queue();
}

Result<RenderTarget> detail::RendererBackendSeam::wrap_native_target(
    Renderer& renderer, WGPUTexture texture,
    const TargetDescriptor& descriptor) {
    if (renderer.impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "Renderer is not initialized"));
    }
    Result<dawn_backend::TargetImpl> wrapped = dawn_backend::wrap_target_impl(
        texture, descriptor, renderer.impl_->gpu.generation());
    if (!wrapped.has_value()) {
        return std::unexpected(wrapped.error());
    }
    RenderTarget target;
    target.impl_ = std::make_unique<RenderTarget::Impl>();
    target.impl_->texture = std::move(wrapped->texture);
    target.impl_->view = std::move(wrapped->view);
    target.impl_->metadata = wrapped->metadata;
    target.impl_->borrowed = wrapped->borrowed;
    target.impl_->borrowed_texture = wrapped->borrowed_texture;
    target.impl_->owner = &renderer;
    return target;
}

Result<Submission> detail::RendererBackendSeam::render_composited(
    Renderer& renderer, const RenderFrame& frame, RenderTarget& target,
    const RenderOptions& options, WGPUTextureView backdrop_view,
    WGPUBindGroup backdrop_group) {
    if (renderer.impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "Renderer is not initialized"));
    }
    if (backdrop_view == nullptr || backdrop_group == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "render_composited: the authorized backdrop lease must be "
            "complete"));
    }
    return render_path(renderer, frame, target, options, backdrop_view,
                        backdrop_group);
}

dawn_backend::BindGroupHandle
detail::RendererBackendSeam::make_source_group(Renderer& renderer,
                                               WGPUTextureView view) {
    if (renderer.impl_ == nullptr || view == nullptr) {
        return {};
    }
    return renderer.impl_->pipelines.make_source_group(
        renderer.impl_->gpu.device(), view,
        renderer.impl_->pipelines.linear_sampler());
}

} // namespace fluido
