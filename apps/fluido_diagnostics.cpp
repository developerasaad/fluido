// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// fluido-diagnostics: the hardware and environment diagnostics tool of
// the testing package (the owner's Phase 6 mandate). It reports what the
// actual interfaces provide - the pinned Dawn C API for the adapter,
// Vulkan limits and feature availability, the real headless renderer for
// frame measurements, libwayland-client for the compositor's advertised
// protocols and GDBus for the accessibility bus. Software rendering is
// distinguished from a physical GPU; capability enumeration is never
// presented as proven interoperability (the independent DMA-BUF fixture
// of the package is the real interop probe).
//
// Usage: fluido-diagnostics [--frames N] [--output FILE]
//   --frames N    rendered frames of the timing measurement (default 60)
//   --output FILE also write the report to FILE

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <fluido/application/application.hpp>
#include <fluido/application/window.hpp>
#include <fluido/embedding/dawn.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/time.hpp>
#include <fluido/graphics/painter.hpp>
#include <fluido/graphics/renderer.hpp>
#include <fluido/runtime/headless.hpp>
#include <fluido/runtime/runtime.hpp>
#include <fluido/runtime/surface.hpp>
#include <fluido/ui/label.hpp>
#include <fluido/ui/stack.hpp>
#include <fluido/ui/panel.hpp>
#include <fluido/version.hpp>

#include <gio/gio.h>
#include <wayland-client.h>
#include <webgpu/webgpu.h>

using namespace fluido;

namespace {

// The accumulated report (stdout plus the optional --output file).
struct Report {
    std::string text;

    void line(const std::string& entry) {
        text += entry;
        text += '\n';
        std::fputs(entry.c_str(), stdout);
        std::fputc('\n', stdout);
    }
};

// ---------------------------------------------------------------------------
// The adapter enumeration of the pinned Dawn C API (the same request path
// the renderer's device creation uses, played here by a querying host; a
// capability query only - no device is created).
// ---------------------------------------------------------------------------
struct AdapterRequest {
    WGPURequestAdapterStatus status = WGPURequestAdapterStatus_Error;
    WGPUAdapter adapter = nullptr;
};

void on_adapter(WGPURequestAdapterStatus status, WGPUAdapter adapter,
                WGPUStringView, void* userdata1, void*) {
    auto* out = static_cast<AdapterRequest*>(userdata1);
    out->status = status;
    out->adapter = adapter;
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

std::string string_view_of(const WGPUStringView& view) {
    if (view.data == nullptr) {
        return "(unavailable)";
    }
    return std::string(view.data, view.length);
}

void report_gpu_section(Report& report) {
    const WGPUInstanceFeatureName timed =
        WGPUInstanceFeatureName_TimedWaitAny;
    WGPUInstanceDescriptor instance_descriptor{};
    instance_descriptor.requiredFeatureCount = 1;
    instance_descriptor.requiredFeatures = &timed;
    WGPUInstance instance = wgpuCreateInstance(&instance_descriptor);
    if (instance == nullptr) {
        report.line("GPU adapter: no Dawn instance (Vulkan loader "
                    "unavailable)");
        return;
    }
    WGPURequestAdapterOptions options{};
    options.backendType = WGPUBackendType_Vulkan;
    options.powerPreference = WGPUPowerPreference_HighPerformance;
    AdapterRequest request;
    WGPURequestAdapterCallbackInfo callback{};
    callback.mode = WGPUCallbackMode_WaitAnyOnly;
    callback.callback = &on_adapter;
    callback.userdata1 = &request;
    const WGPUFuture future =
        wgpuInstanceRequestAdapter(instance, &options, callback);
    wait_future(instance, future);
    if (request.status != WGPURequestAdapterStatus_Success ||
        request.adapter == nullptr) {
        report.line("GPU adapter: none (Vulkan backend request failed; "
                    "a working Vulkan loader and driver are required)");
        wgpuInstanceRelease(instance);
        return;
    }

    WGPUAdapterInfo info{};
    if (wgpuAdapterGetInfo(request.adapter, &info) == WGPUStatus_Success) {
        report.line("GPU adapter vendor: " +
                    string_view_of(info.vendor));
        report.line("GPU adapter architecture: " +
                    string_view_of(info.architecture));
        report.line("GPU adapter device: " + string_view_of(info.device));
        report.line("GPU adapter description: " +
                    string_view_of(info.description));
        report.line("GPU adapter ids: vendor 0x" +
                    [&] {
                        char buffer[16]{};
                        std::snprintf(buffer, sizeof(buffer), "%04x",
                                      info.vendorID);
                        return std::string(buffer);
                    }() +
                    ", device 0x" +
                    [&] {
                        char buffer[16]{};
                        std::snprintf(buffer, sizeof(buffer), "%04x",
                                      info.deviceID);
                        return std::string(buffer);
                    }());
        switch (info.adapterType) {
        case WGPUAdapterType_DiscreteGPU:
            report.line("GPU adapter type: discrete GPU (physical)");
            break;
        case WGPUAdapterType_IntegratedGPU:
            report.line("GPU adapter type: integrated GPU (physical)");
            break;
        case WGPUAdapterType_CPU:
            report.line(
                "GPU adapter type: CPU adapter (SOFTWARE RENDERING - not a "
                "physical GPU)");
            break;
        default:
            report.line("GPU adapter type: unknown");
            break;
        }
        if (info.backendType != WGPUBackendType_Vulkan) {
            report.line("GPU backend: unexpected non-Vulkan backend (" +
                         std::to_string(int(info.backendType)) + ")");
        } else {
            report.line("GPU backend: Vulkan (Dawn Native)");
        }
        if (info.subgroupMaxSize > 0) {
            report.line("GPU subgroup size: " +
                        std::to_string(info.subgroupMinSize) + ".." +
                        std::to_string(info.subgroupMaxSize));
        }
        wgpuAdapterInfoFreeMembers(info);
    } else {
        report.line("GPU adapter: wgpuAdapterGetInfo failed");
    }

    WGPULimits limits{};
    if (wgpuAdapterGetLimits(request.adapter, &limits) ==
        WGPUStatus_Success) {
        report.line("GPU limits: maxTextureDimension2D=" +
                    std::to_string(limits.maxTextureDimension2D) +
                    ", maxBufferSize=" +
                    std::to_string(limits.maxBufferSize) +
                    ", maxColorAttachments=" +
                    std::to_string(limits.maxColorAttachments));
    }

    const bool timestamp_query =
        wgpuAdapterHasFeature(request.adapter,
                              WGPUFeatureName_TimestampQuery) != 0;
    report.line(std::string("GPU feature TimestampQuery: ") +
                (timestamp_query ? "available" : "unavailable"));
    const bool dmabuf =
        wgpuAdapterHasFeature(
            request.adapter, WGPUFeatureName_SharedTextureMemoryDmaBuf) != 0;
    report.line(std::string("GPU feature SharedTextureMemoryDmaBuf: ") +
                (dmabuf ? "available" : "unavailable"));
    const bool syncfd =
        wgpuAdapterHasFeature(request.adapter,
                              WGPUFeatureName_SharedFenceSyncFD) != 0;
    report.line(std::string("GPU feature SharedFenceSyncFD: ") +
                (syncfd ? "available" : "unavailable"));
    report.line("GPU external interop: capability enumeration only - the "
                "independent DMA-BUF producer/consumer fixture "
                "(tests/dmabuf_interop) is the actual proof");
    wgpuAdapterRelease(request.adapter);
    wgpuInstanceRelease(instance);
}

// ---------------------------------------------------------------------------
// The real renderer measurements: the headless route renders frames and
// captures readbacks while the wall clock measures the round trip.
// ---------------------------------------------------------------------------
void report_render_section(Report& report, int frames) {
    auto created = HeadlessHost::create();
    if (!created.has_value()) {
        report.line("Renderer: headless runtime creation failed: " +
                    created.error().message());
        return;
    }
    std::unique_ptr<HeadlessHost> host = std::move(created.value());

    const Size logical{480.0F, 360.0F};
    const Result<PixelSize> pixels = to_pixel_size(logical, Scale{1.0F});
    if (!pixels.has_value()) {
        report.line("Renderer: metric conversion failed");
        return;
    }
    SurfaceOptions options;
    options.metrics = SurfaceMetrics{logical, *pixels, Scale{1.0F}, 1};
    options.alpha = SurfaceAlpha::Opaque;
    const Result<SurfaceId> made = host->create_surface(options);
    if (!made.has_value()) {
        report.line("Renderer: surface creation failed: " +
                    made.error().message());
        return;
    }
    Surface* surface = host->find_surface(*made);
    if (surface == nullptr) {
        report.line("Renderer: the surface is missing");
        return;
    }
    auto root = std::make_unique<Stack>(Axis::Vertical);
    root->set_padding(Insets{16.0F, 14.0F, 16.0F, 14.0F});
    auto& label = root->emplace<Label>("fluido-diagnostics frame");
    label.set_text_role(TextRole::SectionHeading);
    auto panel = std::make_unique<Panel>();
    panel->add(std::make_unique<Label>("measured panel"));
    root->add(std::move(panel));
    (void)surface->set_root(std::move(root));

    // Warmup and measurement: every capture forces one frame and reads
    // the target back; the monotonic wall time covers prepare, render
    // submit and readback completion of the headless route.
    (void)host->settle(Duration::from_seconds(5.0));
    double total_seconds = 0.0;
    double longest_seconds = 0.0;
    std::uint64_t measured = 0;
    for (int i = 0; i < frames; ++i) {
        const auto started = std::chrono::steady_clock::now();
        const Result<CapturedImage> captured = host->capture(*made);
        if (!captured.has_value()) {
            report.line("Renderer: capture failed: " +
                        captured.error().message());
            return;
        }
        const std::chrono::duration<double> elapsed =
            std::chrono::steady_clock::now() - started;
        total_seconds += elapsed.count();
        longest_seconds = std::max(longest_seconds, elapsed.count());
        ++measured;
    }
    if (measured == 0) {
        report.line("Renderer: no frame was measured");
        return;
    }
    char line[256]{};
    std::snprintf(line, sizeof(line),
                  "Renderer: %llu frame+readback round(s), mean %.2f ms, "
                  "longest %.2f ms (headless offscreen route, %s adapter "
                  "as reported above; not a display presentation "
                  "measurement)",
                  static_cast<unsigned long long>(measured),
                  total_seconds / double(measured) * 1000.0,
                  longest_seconds * 1000.0,
                  "the");
    report.line(line);
    // Accessible resource metrics of the renderer contract.
    Runtime& runtime = host->runtime();
    (void)runtime;
    report.line("Renderer stats contract: RenderStats reports damaged "
                "pixels, render passes, uploads and draws per submission");
}

// ---------------------------------------------------------------------------
// The compositor's advertised protocols: a real wl_display registry
// enumeration (libwayland-client, the same native surface the platform
// domain binds).
// ---------------------------------------------------------------------------
void registry_global(void* data, wl_registry* registry, std::uint32_t global_name,
                     const char* interface, std::uint32_t version) {
    (void)registry;
    (void)global_name;
    Report* report = static_cast<Report*>(data);
    char line[256]{};
    std::snprintf(line, sizeof(line), "Wayland protocol: %s (version %u)",
                  interface, version);
    report->line(line);
}

void registry_remove(void*, wl_registry*, std::uint32_t) {}

void report_wayland_section(Report& report) {
    const char* socket = std::getenv("WAYLAND_DISPLAY");
    if (socket == nullptr || *socket == '\0') {
        report.line(
            "Wayland session: none (WAYLAND_DISPLAY is unset; the native "
            "window and scaling sections need a live compositor)");
        return;
    }
    report.line(std::string("Wayland session: ") + socket);
    wl_display* display = wl_display_connect(socket);
    if (display == nullptr) {
        report.line("Wayland connection: failed to connect the socket");
        return;
    }
    wl_registry_listener listener{};
    listener.global = registry_global;
    listener.global_remove = registry_remove;
    wl_registry* registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &listener, &report);
    wl_display_roundtrip(display);
    wl_display_roundtrip(display);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
}

// ---------------------------------------------------------------------------
// The compositor-confirmed window metrics of a live session: the real
// Application presents one window and reports the configure the
// compositor actually sent (confirmed size, effective scale).
// ---------------------------------------------------------------------------
void report_native_window_section(Report& report) {
    const char* socket = std::getenv("WAYLAND_DISPLAY");
    if (socket == nullptr || *socket == '\0') {
        report.line(
            "Native window: no live session (skipped; the headless "
            "surface above covers the offscreen route)");
        return;
    }
    ApplicationOptions options;
    options.quit_on_last_window_close = true;
    auto created = Application::create(options);
    if (!created.has_value()) {
        report.line("Native window: application creation failed: " +
                    created.error().message());
        return;
    }
    std::unique_ptr<Application> app = std::move(created.value());
    WindowOptions window_options;
    window_options.title = "fluido-diagnostics";
    window_options.size = Size{400.0F, 300.0F};
    auto window_id = app->create_window(window_options);
    if (!window_id.has_value()) {
        report.line("Native window: window creation failed: " +
                    window_id.error().message());
        return;
    }
    Window* window = app->find_window(*window_id);
    if (window == nullptr || window->surface() == nullptr) {
        report.line("Native window: the window or its surface is missing");
        return;
    }
    // A bounded wait for the compositor's first configure, then the
    // confirmed state and the effective scale of the metrics.
    struct Watch {
        Application* app;
        Window* window;
        std::chrono::steady_clock::time_point deadline;
    } watch{app.get(), window,
            std::chrono::steady_clock::now() + std::chrono::seconds(3)};
    std::function<void(Runtime&)> watcher;
    watcher = [&watch, &watcher, &runtime = app->runtime()](Runtime&) {
        if (watch.window->confirmed_size().is_valid() ||
            std::chrono::steady_clock::now() >= watch.deadline) {
            watch.app->quit(0);
            return;
        }
        (void)runtime.post(watcher);
    };
    (void)app->runtime().post(watcher);
    const Result<int> outcome = app->run();
    if (!outcome.has_value()) {
        report.line("Native window: run failed: " +
                    outcome.error().message());
        return;
    }
    const SurfaceMetrics& metrics = window->surface()->metrics();
    report.line(
        "Native window: confirmed logical size " +
        std::to_string(
            static_cast<unsigned>(window->confirmed_size().width)) +
        "x" +
        std::to_string(
            static_cast<unsigned>(window->confirmed_size().height)) +
        ", pixel extent " + std::to_string(metrics.pixels.width) + "x" +
        std::to_string(metrics.pixels.height) + ", effective scale " +
        std::to_string(metrics.scale.value));
}

// ---------------------------------------------------------------------------
// The accessibility bus: the real GDBus route the platform provider uses
// (org.a11y.Bus on the session bus).
// ---------------------------------------------------------------------------
void report_accessibility_section(Report& report) {
    GError* error = nullptr;
    GDBusConnection* bus =
        g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
    if (bus == nullptr) {
        report.line(std::string("Accessibility bus: no session bus (") +
                    (error != nullptr && error->message != nullptr
                         ? error->message
                         : "unavailable") +
                    ")");
        if (error != nullptr) {
            g_error_free(error);
        }
        return;
    }
    GVariant* address = g_dbus_connection_call_sync(
        bus, "org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus", "GetAddress",
        nullptr, G_VARIANT_TYPE("(s)"), G_DBUS_CALL_FLAGS_NONE, 2000,
        nullptr, &error);
    if (address == nullptr) {
        report.line(
            "Accessibility bus: org.a11y.Bus is not reachable (no AT-SPI "
            "registry serving this session)");
        if (error != nullptr) {
            g_error_free(error);
        }
        g_object_unref(bus);
        return;
    }
    const gchar* socket_path = nullptr;
    g_variant_get(address, "(&s)", &socket_path);
    report.line(std::string("Accessibility bus: reachable (") +
                (socket_path != nullptr ? socket_path : "") + ")");
    g_variant_unref(address);
    g_object_unref(bus);
}

} // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    int frames = 60;
    std::string output_path;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = std::atoi(argv[++i]);
            if (frames <= 0) {
                frames = 60;
            }
        } else if (std::strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            output_path = argv[++i];
        } else {
            std::fprintf(stderr,
                         "usage: fluido-diagnostics [--frames N] "
                         "[--output FILE]\n");
            return 2;
        }
    }

    Report report;
    report.line("fluido-diagnostics report");
    report.line(std::string("Fluido version: ") +
                std::string(fluido::version_string()));
    report.line("");

    report.line("--- GPU adapter and backend ---");
    report_gpu_section(report);
    report.line("");

    report.line("--- Renderer measurements ---");
    report_render_section(report, frames);
    report.line("");

    report.line("--- Wayland ---");
    report_wayland_section(report);
    report.line("");

    report.line("--- Native window ---");
    report_native_window_section(report);
    report.line("");

    report.line("--- Accessibility ---");
    report_accessibility_section(report);

    if (!output_path.empty()) {
        std::FILE* file = std::fopen(output_path.c_str(), "w");
        if (file != nullptr) {
            std::fputs(report.text.c_str(), file);
            std::fclose(file);
        } else {
            std::fprintf(stderr,
                         "fluido-diagnostics: writing %s failed\n",
                         output_path.c_str());
            return 1;
        }
    }
    return 0;
}
