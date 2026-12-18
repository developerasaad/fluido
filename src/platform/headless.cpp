// Port of headless.rs. See include/fluido/headless.hpp.

#include <algorithm>
#include <chrono>
#include <cstring>
#include <vector>

#include <fluido/headless.hpp>

#include "rendering/renderer.hpp"

namespace fluido {

struct Headless::Impl {
    Gpu gpu;
    std::optional<Renderer> renderer;
    WGPUTexture target = nullptr;
    WGPUTextureView view = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    float ppp = 1.0f;
    double time = 0.0;
    Peaks peaks;
};

Headless::Headless()
    : impl_(std::make_unique<Impl>()) {}

Headless::~Headless() {
    if (impl_ == nullptr) {
        return;
    }
    if (impl_->view != nullptr) wgpuTextureViewRelease(impl_->view);
    if (impl_->target != nullptr) wgpuTextureRelease(impl_->target);
}

Headless::Headless(Headless&&) noexcept = default;
Headless& Headless::operator=(Headless&&) noexcept = default;

std::expected<Headless, std::string> Headless::make(
    std::uint32_t width, std::uint32_t height, float pixels_per_point) {
    Headless out;
    out.impl_->gpu = Gpu::make_instance();
    auto ok = out.impl_->gpu.request_device(nullptr, true);
    if (!ok) {
        return std::unexpected(ok.error());
    }
    const WGPUTextureFormat format = WGPUTextureFormat_RGBA8Unorm;
    out.impl_->renderer.emplace(out.impl_->gpu, format);
    out.ctx.quality = Quality::Full;
    WGPUTextureDescriptor desc{};
    desc.label = WGPUStringView{"headless", WGPU_STRLEN};
    desc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
    desc.size = {width, height, 1};
    desc.format = format;
    out.impl_->target = wgpuDeviceCreateTexture(out.impl_->gpu.device, &desc);
    out.impl_->view = wgpuTextureCreateView(out.impl_->target, nullptr);
    out.impl_->width = width;
    out.impl_->height = height;
    out.impl_->ppp = pixels_per_point;
    return out;
}

std::string Headless::describe() const {
    return impl_->gpu.describe();
}

void Headless::step(App& app, double dt, const std::vector<Event>& events) {
    impl_->time += dt;
    const Vec2 size = vec2(
                          static_cast<float>(impl_->width), static_cast<float>(impl_->height))
                    / impl_->ppp;
    const auto t0 = std::chrono::steady_clock::now();
    run_ui(ctx, app, info, size, impl_->ppp, impl_->time, events);
    info.ui_ms =
        std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count() * 1000.0f;
    for (const ImageUpload& u : ctx.uploads()) {
        impl_->renderer->add_image(u.w, u.h, u.rgba.data());
    }
    ctx.uploads().clear();
    impl_->renderer->upload_atlas(ctx.text);
    for (ImageId id : ctx.removed_images()) {
        impl_->renderer->remove_image(id);
    }
    ctx.removed_images().clear();
    const auto t1 = std::chrono::steady_clock::now();
    impl_->renderer->render(
        ctx.paint().data, impl_->view, impl_->width, impl_->height);
    info.encode_ms =
        std::chrono::duration<float>(std::chrono::steady_clock::now() - t1).count() * 1000.0f;
    // Wait for the GPU to finish before the caller reads pixels.
    wgpuInstanceWaitAny(impl_->gpu.instance, 0, nullptr, 1000'000'000ull);
    wgpuInstanceProcessEvents(impl_->gpu.instance);
    wgpuInstanceWaitAny(impl_->gpu.instance, 0, nullptr, 1000'000'000ull);
    const auto& stats = impl_->renderer->poll_stats();
    ctx.apply_stats(stats);
    info.gpu = impl_->renderer->frame_stats;
    const FrameTimes last{
        info.ui_ms, info.encode_ms, info.gpu.gpu_ms_last, static_cast<float>(dt * 1000.0)};
    info.last = last;
    info.peak = impl_->peaks.add(impl_->time, last);
}

void Headless::settle(App& app, double max) {
    const double end = impl_->time + max;
    int quiet = 0;
    while (impl_->time < end && quiet < 6) {
        static const std::vector<Event> none;
        step(app, 1.0 / 60.0, none);
        const bool waiting = ctx.repaint_deadline() && *ctx.repaint_deadline() <= end;
        quiet = (ctx.wants_repaint() || waiting) ? 0 : quiet + 1;
    }
}

void Headless::set_full_redraw(bool on) {
    impl_->renderer->set_full_redraw(on);
}

void Headless::set_half_resolution(bool on) {
    impl_->renderer->set_half_resolution(on);
}

bool Headless::last_frame_partial() const {
    const std::uint64_t w =
        (impl_->width + 31) / 32 * 32;
    const std::uint64_t h =
        (impl_->height + 31) / 32 * 32;
    return info.gpu.redrawn_px < w * h;
}

std::vector<std::uint8_t> Headless::pixels() const {
    const std::uint32_t w = impl_->width;
    const std::uint32_t h = impl_->height;
    constexpr std::uint32_t ALIGN = 256;
    const std::uint32_t row = (w * 4 + ALIGN - 1) / ALIGN * ALIGN;
    WGPUBufferDescriptor desc{};
    desc.label = WGPUStringView{"pixels", WGPU_STRLEN};
    desc.size = static_cast<std::uint64_t>(row) * h;
    desc.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
    WGPUBuffer buf = wgpuDeviceCreateBuffer(impl_->gpu.device, &desc);
    WGPUCommandEncoderDescriptor enc_desc{};
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(impl_->gpu.device, &enc_desc);
    WGPUTexelCopyTextureInfo src{};
    src.texture = impl_->target;
    src.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferInfo dst{};
    dst.buffer = buf;
    dst.layout.bytesPerRow = row;
    dst.layout.rowsPerImage = h;
    const WGPUExtent3D size{w, h, 1};
    wgpuCommandEncoderCopyTextureToBuffer(enc, &src, &dst, &size);
    WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(impl_->gpu.queue, 1, &cmd);
    wgpuCommandEncoderRelease(enc);

    std::uint8_t state = 1;
    WGPUBufferMapCallbackInfo map_info{};
    map_info.mode = WGPUCallbackMode_WaitAnyOnly;
    map_info.callback = [](WGPUMapAsyncStatus, WGPUStringView, void* userdata1, void*) {
        *static_cast<std::uint8_t*>(userdata1) = 2;
    };
    map_info.userdata1 = &state;
    wgpuBufferMapAsync(buf, WGPUMapMode_Read, 0, WGPU_WHOLE_MAP_SIZE, map_info);
    // Block until the pixels are readable, as the reference's wait on the
    // device does.
    while (state == 1) {
        wgpuInstanceProcessEvents(impl_->gpu.instance);
        wgpuInstanceWaitAny(impl_->gpu.instance, 0, nullptr, 1000'000ull);
    }
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(w) * h * 4);
    if (state == 2) {
        const std::uint8_t* view = static_cast<const std::uint8_t*>(
            wgpuBufferGetConstMappedRange(buf, 0, static_cast<std::size_t>(row) * h));
        if (view != nullptr) {
            for (std::uint32_t y = 0; y < h; ++y) {
                const std::size_t at = static_cast<std::size_t>(y) * row;
                out.insert(out.end(), view + at, view + at + static_cast<std::size_t>(w) * 4);
            }
        }
        wgpuBufferUnmap(buf);
    }
    wgpuBufferRelease(buf);
    return out;
}

}  // namespace fluido
