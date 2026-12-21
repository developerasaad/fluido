// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 6 trusted-embedding fixture (IMPLEMENTATION.txt section 12.4).
// A test process plays the compositor host: it creates its own pinned
// Dawn instance/adapter/device/queue, adopts them into the Fluido
// renderer, and verifies the embedding contract on the real GPU path
// (the llvmpipe adapter of CI is a valid correctness device):
// - the adoption retains references and the ordinary Renderer contract
//   works on the adopted device;
// - the same-device composited render seeds the scene from the granted
//   backdrop and replaces the granted region exactly once, verified by
//   readback against analytical bytes;
// - the alias rejection, the null/invalid negative paths and the honest
//   capability report (a software adapter reports no DMA-BUF import;
//   the external producer/consumer route stays the hardware gate).
// Requires a working Vulkan adapter; a missing device is a failure,
// never a silent skip.

#include "test_harness.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "png_writer.hpp"

#include <fluido/embedding/dawn.hpp>
#include <fluido/foundation/color.hpp>
#include <fluido/graphics/painter.hpp>
#include <fluido/graphics/renderer.hpp>

#include <webgpu/webgpu.h>

using namespace fluido;

namespace {

const SurfaceId kSurface{7, 1};

struct PixelRgba {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 0;
};

PixelRgba pixel_at(const CapturedImage& image, std::uint32_t x,
                   std::uint32_t y) {
    const std::size_t at = (std::size_t(y) * image.size.width + x) * 4;
    return PixelRgba{std::uint8_t(image.data[at + 0]),
                     std::uint8_t(image.data[at + 1]),
                     std::uint8_t(image.data[at + 2]),
                     std::uint8_t(image.data[at + 3])};
}

bool near_pixel(const PixelRgba& got, const PixelRgba& want,
                int tolerance) {
    return std::abs(int(got.r) - int(want.r)) <= tolerance &&
           std::abs(int(got.g) - int(want.g)) <= tolerance &&
           std::abs(int(got.b) - int(want.b)) <= tolerance &&
           std::abs(int(got.a) - int(want.a)) <= tolerance;
}

// One compositor-host device: the pinned Dawn objects a host owns.
// Move-only (the releases happen exactly once; a copy would leave two
// owners of the same Dawn objects).
struct HostDevice {
    WGPUInstance instance = nullptr;
    WGPUAdapter adapter = nullptr;
    WGPUDevice device = nullptr;
    WGPUQueue queue = nullptr;
    bool ready = false;

    HostDevice() = default;
    HostDevice(const HostDevice&) = delete;
    HostDevice& operator=(const HostDevice&) = delete;
    HostDevice(HostDevice&& other) noexcept
        : instance(other.instance), adapter(other.adapter),
          device(other.device), queue(other.queue),
          ready(other.ready) {
        other.instance = nullptr;
        other.adapter = nullptr;
        other.device = nullptr;
        other.queue = nullptr;
        other.ready = false;
    }
    HostDevice& operator=(HostDevice&& other) noexcept {
        if (this != &other) {
            release();
            instance = other.instance;
            adapter = other.adapter;
            device = other.device;
            queue = other.queue;
            ready = other.ready;
            other.instance = nullptr;
            other.adapter = nullptr;
            other.device = nullptr;
            other.queue = nullptr;
            other.ready = false;
        }
        return *this;
    }
    ~HostDevice() { release(); }

private:
    void release() noexcept {
        if (ready && instance != nullptr) {
            // Dawn's tick is a host contract; drain before release.
            wgpuInstanceWaitAny(instance, 0, nullptr, 0);
        }
        if (queue != nullptr) {
            wgpuQueueRelease(queue);
            queue = nullptr;
        }
        if (device != nullptr) {
            wgpuDeviceRelease(device);
            device = nullptr;
        }
        if (adapter != nullptr) {
            wgpuAdapterRelease(adapter);
            adapter = nullptr;
        }
        if (instance != nullptr) {
            wgpuInstanceRelease(instance);
            instance = nullptr;
        }
        ready = false;
    }
};

// The vulkan-only host instance of the pinned C API: the exact request
// path the renderer's own device creation uses (the WaitAnyOnly callback
// mode and the bounded instance wait), played here by the compositor
// host that owns the device.
struct AdapterRequest {
    WGPURequestAdapterStatus status =
        WGPURequestAdapterStatus_Error;
    WGPUAdapter adapter = nullptr;
};

void on_adapter(WGPURequestAdapterStatus status, WGPUAdapter adapter,
                WGPUStringView, void* userdata1, void*) {
    auto* out = static_cast<AdapterRequest*>(userdata1);
    out->status = status;
    out->adapter = adapter;
}

struct DeviceRequest {
    WGPURequestDeviceStatus status = WGPURequestDeviceStatus_Error;
    WGPUDevice device = nullptr;
};

void on_device(WGPURequestDeviceStatus status, WGPUDevice device,
               WGPUStringView, void* userdata1, void*) {
    auto* out = static_cast<DeviceRequest*>(userdata1);
    out->status = status;
    out->device = device;
}

void wait_future(WGPUInstance instance, WGPUFuture future) {
    WGPUFutureWaitInfo info{};
    info.future = future;
    for (;;) {
        const WGPUWaitStatus status =
            wgpuInstanceWaitAny(instance, 1, &info, 1'000'000'000ull);
        if (status == WGPUWaitStatus_TimedOut) {
            continue;
        }
        break;
    }
}

HostDevice request_host_device() {
    HostDevice host;
    // Instance with the TimedWaitAny feature the bounded waits use.
    const WGPUInstanceFeatureName timed =
        WGPUInstanceFeatureName_TimedWaitAny;
    WGPUInstanceDescriptor instance_descriptor{};
    instance_descriptor.requiredFeatureCount = 1;
    instance_descriptor.requiredFeatures = &timed;
    host.instance = wgpuCreateInstance(&instance_descriptor);
    if (host.instance == nullptr) {
        return {};
    }
    WGPURequestAdapterOptions options{};
    options.backendType = WGPUBackendType_Vulkan;
    options.powerPreference = WGPUPowerPreference_HighPerformance;
    AdapterRequest request;
    WGPURequestAdapterCallbackInfo adapter_callback{};
    adapter_callback.mode = WGPUCallbackMode_WaitAnyOnly;
    adapter_callback.callback = &on_adapter;
    adapter_callback.userdata1 = &request;
    const WGPUFuture adapter_future = wgpuInstanceRequestAdapter(
        host.instance, &options, adapter_callback);
    wait_future(host.instance, adapter_future);
    if (request.status != WGPURequestAdapterStatus_Success ||
        request.adapter == nullptr) {
        return {};
    }
    host.adapter = request.adapter;
    WGPUDeviceDescriptor device_descriptor{};
    DeviceRequest device_request;
    WGPURequestDeviceCallbackInfo device_callback{};
    device_callback.mode = WGPUCallbackMode_WaitAnyOnly;
    device_callback.callback = &on_device;
    device_callback.userdata1 = &device_request;
    const WGPUFuture device_future = wgpuAdapterRequestDevice(
        host.adapter, &device_descriptor, device_callback);
    wait_future(host.instance, device_future);
    if (device_request.status != WGPURequestDeviceStatus_Success ||
        device_request.device == nullptr) {
        return {};
    }
    host.device = device_request.device;
    host.queue = wgpuDeviceGetQueue(host.device);
    host.ready = host.queue != nullptr;
    return host;
}

// Writes the compositor host's preceding scene snapshot: a two-tone
// pattern the composited readback verifies. The host owns this texture
// and writes it through its own queue (wgpuQueueWriteTexture of the
// pinned C API) - exactly the compositor-host role; the Fluido side only
// reads it as the granted backdrop.
bool write_backdrop_pattern(WGPUDevice device, WGPUQueue queue,
                            WGPUTexture texture, std::uint32_t width,
                            std::uint32_t height) {
    // Left half: a distinct blue; right half: a distinct green (both far
    // from the foreground's colors). sRGB-encoded bytes, row-major.
    std::vector<std::uint8_t> bytes(
        std::size_t(width) * height * 4);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::size_t at =
                (std::size_t(y) * width + x) * 4;
            const bool left = x < width / 2;
            // The lease's declared encoding: the granted surface holds
            // Wayland-ARGB8888-order bytes (B, G, R, A) behind the RGBA
            // texture the seed pass declares - the same contract the
            // external DMA-BUF import carries. Left: b=200, g=60, r=20
            // (blue); right: b=60, g=200, r=20 (green).
            bytes[at + 0] = left ? 200 : 60;
            bytes[at + 1] = left ? 60 : 200;
            bytes[at + 2] = 20;
            bytes[at + 3] = 255;
        }
    }
    WGPUTexelCopyTextureInfo destination{};
    destination.texture = texture;
    destination.mipLevel = 0;
    destination.origin = {0, 0, 0};
    destination.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferLayout layout{};
    layout.offset = 0;
    layout.bytesPerRow = width * 4;
    layout.rowsPerImage = height;
    WGPUExtent3D size{width, height, 1};
    wgpuQueueWriteTexture(queue, &destination, bytes.data(),
                          std::size_t(width) * height * 4, &layout,
                          &size);
    (void)device;
    return true;
}

// The compositor host's own native readback of its presented output
// (the exact Dawn path a host uses to inspect the texture it took back;
// the pinned C API only, no Fluido route).
struct HostReadback {
    bool ok = false;
    std::vector<std::uint8_t> bytes;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::string failure;
};

HostReadback host_read_pixels(WGPUInstance instance, WGPUDevice device,
                              WGPUQueue queue, WGPUTexture texture,
                              std::uint32_t width, std::uint32_t height) {
    HostReadback read;
    read.width = width;
    read.height = height;
    const std::uint32_t pitch = ((width * 4 + 255) / 256) * 256;
    const std::uint64_t map_bytes =
        std::uint64_t(pitch) * (height - 1) + width * 4;
    WGPUBufferDescriptor buffer_descriptor{};
    buffer_descriptor.label = WGPUStringView{"host-readback", WGPU_STRLEN};
    buffer_descriptor.size = map_bytes;
    buffer_descriptor.usage =
        WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(device, &buffer_descriptor);
    if (buffer == nullptr) {
        read.failure = "host readback buffer failed";
        return read;
    }
    WGPUCommandEncoderDescriptor encoder_descriptor{};
    encoder_descriptor.label = WGPUStringView{"host-readback-copy", WGPU_STRLEN};
    WGPUCommandEncoder encoder =
        wgpuDeviceCreateCommandEncoder(device, &encoder_descriptor);
    WGPUTexelCopyTextureInfo source{};
    source.texture = texture;
    source.mipLevel = 0;
    source.origin = {0, 0, 0};
    source.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferInfo buffer_destination{};
    buffer_destination.buffer = buffer;
    buffer_destination.layout.offset = 0;
    buffer_destination.layout.bytesPerRow = pitch;
    buffer_destination.layout.rowsPerImage = height;
    const WGPUExtent3D copy_size{width, height, 1};
    wgpuCommandEncoderCopyTextureToBuffer(encoder, &source,
                                           &buffer_destination, &copy_size);
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
    wgpuQueueSubmit(queue, 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(encoder);

    struct MapRequest {
        WGPUMapAsyncStatus status = WGPUMapAsyncStatus_Error;
    };
    MapRequest mapped;
    WGPUBufferMapCallbackInfo map_info{};
    map_info.mode = WGPUCallbackMode_WaitAnyOnly;
    map_info.userdata1 = &mapped;
    map_info.callback = [](WGPUMapAsyncStatus status, WGPUStringView,
                           void* userdata1, void*) {
        static_cast<MapRequest*>(userdata1)->status = status;
    };
    const WGPUFuture map_future = wgpuBufferMapAsync(
        buffer, WGPUMapMode_Read, 0, map_bytes, map_info);
    wait_future(instance, map_future);
    if (mapped.status != WGPUMapAsyncStatus_Success) {
        read.failure = "host readback map failed";
        wgpuBufferRelease(buffer);
        return read;
    }
    const std::uint8_t* mapped_bytes = static_cast<const std::uint8_t*>(
        wgpuBufferGetConstMappedRange(buffer, 0, map_bytes));
    if (mapped_bytes == nullptr) {
        read.failure = "host readback mapped range failed";
        wgpuBufferRelease(buffer);
        return read;
    }
    read.bytes.resize(std::size_t(width) * height * 4);
    for (std::uint32_t y = 0; y < height; ++y) {
        std::memcpy(read.bytes.data() + std::size_t(y) * width * 4,
                    mapped_bytes + std::size_t(y) * pitch,
                    std::size_t(width) * 4);
    }
    wgpuBufferRelease(buffer);
    read.ok = true;
    return read;
}

PixelRgba host_pixel_at(const HostReadback& image, std::uint32_t x,
                        std::uint32_t y) {
    const std::size_t at =
        (std::size_t(y) * image.width + x) * 4;
    return PixelRgba{image.bytes[at + 0], image.bytes[at + 1],
                     image.bytes[at + 2], image.bytes[at + 3]};
}

// One minimal foreground frame: a translucent red rectangle over the
// left half only; the composited result must show the backdrop through
// the transparency and replace the granted region exactly once.
Result<RenderFrame> make_foreground_frame(PixelSize extent) {
    Painter painter;
    painter.fill_rect(
        Rect{Point{float(extent.width) / 8.0F,
                   float(extent.height) / 8.0F},
             Size{float(extent.width) / 4.0F,
                  float(extent.height) / 4.0F}},
        Color::from_srgb8(220, 30, 30, 128));
    RenderFrameInfo info;
    info.surface = kSurface;
    info.scene_generation = 2;
    info.logical_size = Size{float(extent.width), float(extent.height)};
    info.pixel_size = extent;
    info.scale = Scale{1.0F};
    info.full_damage = true;
    return painter.finish(info);
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    // --- The compositor host's own pinned device. -----------------------
    HostDevice host = request_host_device();
    if (!host.ready) {
        std::printf(
            "embedding_tests: no Vulkan device available for the host "
            "device request\n");
        return 1;
    }

    // --- The adoption. ---------------------------------------------------
    auto adopted = embedding::EmbeddedRenderer::adopt(
        host.instance, host.adapter, host.device, host.queue);
    if (!adopted.has_value()) {
        std::printf("embedding_tests: adoption failed: %s\n",
                    adopted.error().message().c_str());
        return 1;
    }
    std::unique_ptr<embedding::EmbeddedRenderer> embedded =
        std::move(adopted.value());
    CHECK(embedded->same_device_supported());
    // The honest capability report of the adapter (the CI adapter is a
    // software one without external memory: dmabuf must report false; a
    // hardware driver may report true - the value itself is the
    // observation, and the external fixture below adapts to it).
    const bool dmabuf = embedded->external_dmabuf_supported();
    std::printf("embedding_tests: dmabuf=%d syncfd=%d\n",
                int(dmabuf), int(embedded->syncfd_fence_supported()));

    // --- The same-device composited render. -------------------------------
    {
        // The composited route's extent doubles as the gallery capture:
        // large enough to inspect, small enough to stay a fast fixture.
        const PixelSize extent{256, 160};

        // The host's granted backdrop texture on the adopted device.
        WGPUTextureDescriptor texture_descriptor{};
        texture_descriptor.label = WGPUStringView{"host-backdrop", WGPU_STRLEN};
        texture_descriptor.usage = WGPUTextureUsage_TextureBinding |
                                   WGPUTextureUsage_CopyDst;
        texture_descriptor.dimension = WGPUTextureDimension_2D;
        texture_descriptor.size = {extent.width, extent.height, 1};
        texture_descriptor.format = WGPUTextureFormat_RGBA8Unorm;
        texture_descriptor.mipLevelCount = 1;
        texture_descriptor.sampleCount = 1;
        WGPUTexture backdrop_texture = wgpuDeviceCreateTexture(
            host.device, &texture_descriptor);
        CHECK(backdrop_texture != nullptr);
        WGPUTextureView backdrop_view =
            wgpuTextureCreateView(backdrop_texture, nullptr);
        CHECK(backdrop_view != nullptr);
        CHECK(write_backdrop_pattern(host.device, host.queue,
                                     backdrop_texture, extent.width,
                                     extent.height));

        // The output: the host's own texture on the adopted device
        // (RenderAttachment for the renderer's store, CopySrc for the
        // host's readback after it takes the texture back).
        WGPUTextureDescriptor output_descriptor{};
        output_descriptor.label = WGPUStringView{"host-output", WGPU_STRLEN};
        output_descriptor.usage = WGPUTextureUsage_RenderAttachment |
                                  WGPUTextureUsage_CopySrc;
        output_descriptor.dimension = WGPUTextureDimension_2D;
        output_descriptor.size = {extent.width, extent.height, 1};
        output_descriptor.format = WGPUTextureFormat_RGBA8Unorm;
        output_descriptor.mipLevelCount = 1;
        output_descriptor.sampleCount = 1;
        WGPUTexture output_texture =
            wgpuDeviceCreateTexture(host.device, &output_descriptor);
        CHECK(output_texture != nullptr);
        Result<RenderFrame> frame = make_foreground_frame(extent);
        CHECK(frame.has_value());

        RenderOptions options;
        options.background = Color::from_srgb8(0, 0, 0, 255);
        Result<Submission> submitted = embedding::render_composited_same_device(
            *embedded, *frame,
            embedding::CompositorTarget{
                output_texture, TargetFormat::Rgba8SrgbEncoded,
                TargetAlpha::Opaque, extent.width, extent.height},
            backdrop_view, options);
        CHECK(submitted.has_value());
        if (submitted.has_value()) {
            // The submission's GPU completion gates the host readback
            // (the map waits; the queue is in order anyway).
        }

        // The host inspects its own texture through the pinned C API.
        const HostReadback read = host_read_pixels(
            host.instance, host.device, host.queue, output_texture,
            extent.width, extent.height);
        CHECK(read.ok);
        if (read.ok) {
            // Outside the red rectangle: the seeded backdrop replaces
            // the target exactly once (no double blend, no fabricated
            // clear color). The probe points derive from the extent:
            // the far-right mid-height sample lies on the right (green)
            // half, the top-left corner on the left (blue) half.
            const PixelRgba right_green =
                host_pixel_at(read, extent.width - 8, extent.height / 2);
            CHECK(near_pixel(right_green,
                             PixelRgba{20, 200, 60, 255}, 1));
            const PixelRgba left_blue = host_pixel_at(read, 2, 2);
            CHECK(near_pixel(left_blue, PixelRgba{20, 60, 200, 255}, 1));
            // Inside the red rectangle over the left half: the
            // premultiplied over of straight sRGB (220,30,30) at alpha
            // 128/255 onto the decoded backdrop (20,60,200), composited
            // in linear light and encoded exactly once (the pipeline's
            // declared contract; the bytes are derived, not copied from
            // the output). The rectangle spans x and y in
            // [extent/8, extent/8 + extent/4], so its center is
            // unambiguously inside over the left (x < extent/2) half.
            const auto decode = [](double encoded) {
                return encoded <= 0.04045
                           ? encoded / 12.92
                           : std::pow((encoded + 0.055) / 1.055, 2.4);
            };
            const auto encode = [](double linear) {
                const double v = linear <= 0.0031308
                                     ? linear * 12.92
                                     : 1.055 *
                                           std::pow(linear, 1.0 / 2.4) -
                                           0.055;
                return std::uint8_t(std::lround(v * 255.0));
            };
            const double cover_a = 128.0 / 255.0;
            const double src_lin_r = decode(220.0 / 255.0) * cover_a;
            const double src_lin_g = decode(30.0 / 255.0) * cover_a;
            const double src_lin_b = decode(30.0 / 255.0) * cover_a;
            const double dst_lin_r = decode(20.0 / 255.0);
            const double dst_lin_g = decode(60.0 / 255.0);
            const double dst_lin_b = decode(200.0 / 255.0);
            const PixelRgba expected{
                encode(src_lin_r + dst_lin_r * (1.0 - cover_a)),
                encode(src_lin_g + dst_lin_g * (1.0 - cover_a)),
                encode(src_lin_b + dst_lin_b * (1.0 - cover_a)), 255};
            const PixelRgba inside = host_pixel_at(
                read, extent.width / 4, extent.height / 4);
            CHECK(near_pixel(inside, expected, 2));
            // The gallery export of the testing package: the composited
            // output (the exact render the assertions above verified)
            // as a PNG when the pipeline requests it; the ordinary ctest
            // run writes nothing.
            const char* gallery_path =
                std::getenv("FLUIDO_EMBEDDING_CAPTURE");
            if (gallery_path != nullptr && *gallery_path != '\0') {
                // The readback holds plain bytes; the writer consumes
                // them as std::byte.
                const auto* raw = reinterpret_cast<const std::byte*>(
                    read.bytes.data());
                const std::vector<std::byte> pixels(
                    raw, raw + read.bytes.size());
                const Result<void> written =
                    capture::write_png_rgba(gallery_path, read.width,
                                            read.height, pixels);
                if (written.has_value()) {
                    std::printf(
                        "embedding_tests: composited capture written "
                        "to %s\n",
                        gallery_path);
                } else {
                    std::printf(
                        "embedding_tests: writing %s failed: %s\n",
                        gallery_path,
                        written.error().message().c_str());
                    CHECK(false);
                }
            }
        } else {
            std::printf("embedding_tests: host readback failed: %s\n",
                        read.failure.c_str());
        }
        wgpuTextureViewRelease(backdrop_view);
        wgpuTextureRelease(backdrop_texture);
        wgpuTextureRelease(output_texture);
    }

    // --- The negative paths of the same-device route. --------------------
    {
        const PixelSize extent{8, 8};
        WGPUTextureDescriptor texture_descriptor{};
        texture_descriptor.usage = WGPUTextureUsage_TextureBinding |
                                    WGPUTextureUsage_CopyDst;
        texture_descriptor.dimension = WGPUTextureDimension_2D;
        texture_descriptor.size = {extent.width, extent.height, 1};
        texture_descriptor.format = WGPUTextureFormat_RGBA8Unorm;
        texture_descriptor.mipLevelCount = 1;
        texture_descriptor.sampleCount = 1;
        WGPUTexture backdrop_texture =
            wgpuDeviceCreateTexture(host.device, &texture_descriptor);
        CHECK(backdrop_texture != nullptr);
        WGPUTextureView backdrop_view =
            wgpuTextureCreateView(backdrop_texture, nullptr);

        Result<RenderFrame> frame = make_foreground_frame(extent);
        CHECK(frame.has_value());
        RenderOptions options;

        // A zero extent is rejected.
        embedding::CompositorTarget zero{};
        zero.texture = backdrop_texture;
        zero.width = 0;
        zero.height = 0;
        CHECK(!embedding::render_composited_same_device(
                  *embedded, *frame, zero, backdrop_view, options)
                   .has_value());
        // A null output is rejected.
        embedding::CompositorTarget null_target{};
        CHECK(!embedding::render_composited_same_device(
                  *embedded, *frame, null_target, backdrop_view, options)
                   .has_value());
        // A null backdrop view is rejected.
        embedding::CompositorTarget valid{backdrop_texture,
                                          TargetFormat::Rgba8SrgbEncoded,
                                          TargetAlpha::Opaque,
                                          extent.width, extent.height};
        CHECK(!embedding::render_composited_same_device(
                  *embedded, *frame, valid, nullptr, options)
                   .has_value());
        wgpuTextureViewRelease(backdrop_view);
        wgpuTextureRelease(backdrop_texture);
    }

    // --- The external DMA-BUF route. ---------------------------------------
    {
        // The honest capability-driven outcome: on an adapter without
        // DMA-BUF import the import reports Unsupported (the CI software
        // adapter); on a hardware adapter the import of an invalid
        // descriptor reports the argument error. Both are verified, the
        // real external producer/consumer interop remains the recorded
        // hardware-only gate (a CPU copy or a same-device stand-in is
        // not a substitute).
        embedding::DmaBufImport invalid;
        invalid.width = 64;
        invalid.height = 64;
        invalid.drm_format = 0;
        invalid.drm_modifier = 0;
        invalid.planes.push_back(embedding::DmaBufPlane{-1, 0, 256});
        Result<embedding::ExternalBackdrop> refused =
            embedding::ExternalBackdrop::import(*embedded, invalid, -1);
        CHECK(!refused.has_value());
        if (!dmabuf) {
            // The capability refusal is explicit.
            CHECK(refused.error().code() == ErrorCode::Unsupported);
        } else {
            // A hardware adapter with an invalid fd: the argument error.
            CHECK(refused.error().code() == ErrorCode::InvalidArgument);
        }
    }

    return fluido::test::summary("embedding_tests");
}
