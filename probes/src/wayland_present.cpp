// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE for details.

// Phase 0 native capability proof A/D (IMPLEMENTATION.txt section 6.4):
// Wayland presentation with a real compositor.
//
// Connects to a running compositor, dumps the advertised globals with
// versions (host capability record), then drives an xdg_surface /
// xdg_toplevel lifecycle: initial commit without a buffer, configure +
// ack, known opaque buffer, known premultiplied translucent buffer,
// resize, frame callbacks, and clean teardown. Composited results are
// captured with the compositor's own screencopy client (grim) for
// programmatic verification by scripts/test.sh. Temporary feasibility
// probe, not production host code.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE  // memfd_create is a glibc extension
#endif

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>

#include <wayland-client.h>

#include "xdg-shell-protocol.h"

namespace {

constexpr int kDefaultWidth = 240;
constexpr int kDefaultHeight = 180;

int g_failures = 0;

void check(bool ok, const char* step) {
    if (ok) {
        std::printf("PASS  %s\n", step);
    } else {
        std::printf("FAIL  %s\n", step);
        ++g_failures;
    }
}

struct Global {
    std::uint32_t name = 0;
    std::string interface;
    std::uint32_t version = 0;
};

struct Client {
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    xdg_wm_base* wm_base = nullptr;
    wl_output* output = nullptr;
    wl_surface* surface = nullptr;
    xdg_surface* xds = nullptr;
    xdg_toplevel* toplevel = nullptr;

    std::vector<Global> globals;

    bool has_compositor = false;
    bool has_shm = false;
    bool has_wm_base = false;
    bool has_output = false;

    // Configure state.
    bool configured = false;
    std::int32_t pending_width = 0;
    std::int32_t pending_height = 0;
    std::int32_t conf_width = 0;
    std::int32_t conf_height = 0;

    // Frame pacing.
    bool frame_done = false;
    int frame_count = 0;

    // Observed output/surface scale (recorded, not asserted).
    std::int32_t output_scale = 0;
    std::int32_t surface_scale = 0;

    bool closed = false;
};

void registry_global(void* data, wl_registry* registry, std::uint32_t name, const char* interface,
                     std::uint32_t version) {
    auto* client = static_cast<Client*>(data);
    Global g{name, interface, version};
    client->globals.push_back(g);
    const std::string ifname = interface;
    if (ifname == "wl_compositor") {
        const std::uint32_t bind_version = version < 4 ? version : 4;
        client->compositor = static_cast<wl_compositor*>(
            wl_registry_bind(registry, name, &wl_compositor_interface, bind_version));
        client->has_compositor = client->compositor != nullptr;
    } else if (ifname == "wl_shm") {
        client->shm = static_cast<wl_shm*>(
            wl_registry_bind(registry, name, &wl_shm_interface, version < 1 ? version : 1));
        client->has_shm = client->shm != nullptr;
    } else if (ifname == "xdg_wm_base") {
        client->wm_base = static_cast<xdg_wm_base*>(
            wl_registry_bind(registry, name, &xdg_wm_base_interface, version < 1 ? version : 1));
        client->has_wm_base = client->wm_base != nullptr;
    } else if (ifname == "wl_output") {
        client->output =
            static_cast<wl_output*>(wl_registry_bind(registry, name, &wl_output_interface, version < 3 ? version : 3));
        client->has_output = client->output != nullptr;
    }
}

void registry_global_remove(void*, wl_registry*, std::uint32_t) {}

const wl_registry_listener kRegistryListener = {&registry_global, &registry_global_remove};

void wm_base_ping(void*, xdg_wm_base* wm_base, std::uint32_t serial) {
    xdg_wm_base_pong(wm_base, serial);
}

const xdg_wm_base_listener kWmBaseListener = {&wm_base_ping};

void toplevel_configure(void* data, xdg_toplevel*, std::int32_t width, std::int32_t height, wl_array*) {
    auto* client = static_cast<Client*>(data);
    client->pending_width = width;
    client->pending_height = height;
}

void toplevel_close(void* data, xdg_toplevel*) {
    static_cast<Client*>(data)->closed = true;
}

void xdg_surface_configure(void* data, xdg_surface* xds, std::uint32_t serial) {
    auto* client = static_cast<Client*>(data);
    xdg_surface_ack_configure(xds, serial);
    client->conf_width = client->pending_width;
    client->conf_height = client->pending_height;
    client->configured = true;
}

void surface_enter(void*, wl_surface*, wl_output*) {}
void surface_leave(void*, wl_surface*, wl_output*) {}

void surface_preferred_buffer_scale(void* data, wl_surface*, std::int32_t scale) {
    static_cast<Client*>(data)->surface_scale = scale;
}
void surface_preferred_buffer_transform(void*, wl_surface*, std::uint32_t) {}

void output_geometry(void*, wl_output*, std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t,
                     const char*, const char*, std::int32_t) {}
void output_mode(void*, wl_output*, std::uint32_t, std::int32_t width, std::int32_t height, std::int32_t refresh) {
    std::printf("output mode: %dx%d @ %d mHz\n", width, height, refresh);
}
void output_done(void*, wl_output*) {}
void output_scale(void* data, wl_output*, std::int32_t factor) {
    static_cast<Client*>(data)->output_scale = factor;
    std::printf("output scale: %d\n", factor);
}
void output_name(void*, wl_output*, const char*) {}
void output_description(void*, wl_output*, const char*) {}

void frame_done(void* data, wl_callback*, std::uint32_t) {
    auto* client = static_cast<Client*>(data);
    client->frame_done = true;
    ++client->frame_count;
}

const wl_callback_listener kFrameListener = {&frame_done};

// Dispatches until `flag` is set or the timeout (ms) expires.
bool dispatch_until(Client& client, const bool& flag, int timeout_ms) {
    const int fd = wl_display_get_fd(client.display);
    int waited = 0;
    const int slice = 50;
    while (!flag && waited < timeout_ms) {
        while (wl_display_prepare_read(client.display) != 0) {
            wl_display_dispatch_pending(client.display);
        }
        // Send any queued requests (the commit that triggers configure)
        // before waiting for events.
        wl_display_flush(client.display);
        pollfd p{fd, POLLIN, 0};
        const int ready = poll(&p, 1, slice);
        if (ready > 0 && (p.revents & POLLIN) != 0) {
            wl_display_read_events(client.display);
            wl_display_dispatch_pending(client.display);
        } else {
            wl_display_cancel_read(client.display);
            waited += slice;
            wl_display_dispatch_pending(client.display);
        }
        if (client.closed) {
            return false;
        }
    }
    return flag;
}

struct ShmBuffer {
    wl_buffer* buffer = nullptr;
    wl_shm_pool* pool = nullptr;
    std::uint32_t* pixels = nullptr;
    std::size_t size = 0;
    int fd = -1;

    ~ShmBuffer() {
        if (buffer != nullptr) wl_buffer_destroy(buffer);
        if (pool != nullptr) wl_shm_pool_destroy(pool);
        if (pixels != nullptr) munmap(pixels, size);
        if (fd >= 0) close(fd);
    }
};

// Creates a width x height ARGB8888 shm buffer and fills it with `fill`
// (called per pixel).
bool create_buffer(ShmBuffer& out, Client& client, int width, int height,
                   void (*fill)(std::uint32_t* pixels, int width, int height)) {
    const std::size_t stride = static_cast<std::size_t>(width) * 4;
    out.size = stride * static_cast<std::size_t>(height);
    out.fd = memfd_create("fluido-present", 0);
    if (out.fd < 0) return false;
    if (ftruncate(out.fd, static_cast<off_t>(out.size)) != 0) return false;
    out.pixels = static_cast<std::uint32_t*>(mmap(nullptr, out.size, PROT_READ | PROT_WRITE, MAP_SHARED, out.fd, 0));
    if (out.pixels == MAP_FAILED) return false;
    out.pool = wl_shm_create_pool(client.shm, out.fd, static_cast<std::int32_t>(out.size));
    if (out.pool == nullptr) return false;
    out.buffer =
        wl_shm_pool_create_buffer(out.pool, 0, width, height, static_cast<std::int32_t>(stride), WL_SHM_FORMAT_ARGB8888);
    if (out.buffer == nullptr) return false;
    fill(out.pixels, width, height);
    return true;
}

void fill_opaque_red(std::uint32_t* pixels, int width, int height) {
    // wl_shm ARGB8888 is premultiplied: 0xAARRGGBB.
    for (int i = 0; i < width * height; ++i) {
        pixels[i] = 0xFFFF0000u;
    }
}

void fill_split(std::uint32_t* pixels, int width, int height) {
    // Left half: opaque red. Right half: premultiplied translucent blue,
    // straight color (0,0,255) with alpha 128 -> premultiplied (0,0,128,128).
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            pixels[y * width + x] = x < width / 2 ? 0xFFFF0000u : 0x80000080u;
        }
    }
}

long file_size(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return 0;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fclose(f);
    return n;
}

bool take_capture(const std::string& dir, const char* name) {
    const std::string path = dir + "/" + name;
    const std::string cmd = "grim '" + path + "'";
    const int rc = std::system(cmd.c_str());
    if (rc != 0) {
        std::printf("FAIL  capture %s: grim exited %d\n", name, rc);
        ++g_failures;
        return false;
    }
    const long bytes = file_size(path);
    if (bytes <= 0) {
        std::printf("FAIL  capture %s: empty or missing file\n", name);
        ++g_failures;
        return false;
    }
    std::printf("PASS  capture %s written (%ld bytes)\n", name, bytes);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("wayland_present: Phase 0 capability proof A (presentation + capability record)\n");
    const char* capture_dir = argc > 1 ? argv[1] : ".";

    Client client;
    client.display = wl_display_connect(nullptr);
    check(client.display != nullptr, "connect to compositor");
    if (client.display == nullptr) {
        std::printf("FAIL  no Wayland display (is the compositor running with WAYLAND_DISPLAY set?)\n");
        return 1;
    }

    client.registry = wl_display_get_registry(client.display);
    wl_registry_add_listener(client.registry, &kRegistryListener, &client);
    wl_display_roundtrip(client.display);

    // Capability record: every advertised global and its version.
    std::printf("--- advertised globals ---\n");
    for (const auto& g : client.globals) {
        std::printf("global: %s v%u\n", g.interface.c_str(), g.version);
    }
    std::printf("--- end globals ---\n");

    check(client.has_compositor && client.has_shm && client.has_wm_base,
          "required globals bound (wl_compositor, wl_shm, xdg_wm_base)");
    if (!client.has_compositor || !client.has_shm || !client.has_wm_base) return 1;

    if (client.wm_base != nullptr) {
        xdg_wm_base_add_listener(client.wm_base, &kWmBaseListener, &client);
    }

    client.surface = wl_compositor_create_surface(client.compositor);
    check(client.surface != nullptr, "create wl_surface");
    if (client.surface == nullptr) return 1;
    {
        wl_surface_listener surface_listener{};
        surface_listener.enter = &surface_enter;
        surface_listener.leave = &surface_leave;
        surface_listener.preferred_buffer_scale = &surface_preferred_buffer_scale;
        surface_listener.preferred_buffer_transform = &surface_preferred_buffer_transform;
        wl_surface_add_listener(client.surface, &surface_listener, &client);
    }
    if (client.output != nullptr) {
        wl_output_listener output_listener{};
        output_listener.geometry = &output_geometry;
        output_listener.mode = &output_mode;
        output_listener.done = &output_done;
        output_listener.scale = &output_scale;
        output_listener.name = &output_name;
        output_listener.description = &output_description;
        wl_output_add_listener(client.output, &output_listener, &client);
        wl_display_roundtrip(client.display);
    }

    // xdg lifecycle: initial commit without a buffer, then configure/ack.
    client.xds = xdg_wm_base_get_xdg_surface(client.wm_base, client.surface);
    check(client.xds != nullptr, "create xdg_surface");
    if (client.xds == nullptr) return 1;
    {
        xdg_surface_listener xds_listener{};
        xds_listener.configure = &xdg_surface_configure;
        xdg_surface_add_listener(client.xds, &xds_listener, &client);
    }
    client.toplevel = xdg_surface_get_toplevel(client.xds);
    check(client.toplevel != nullptr, "create xdg_toplevel");
    if (client.toplevel == nullptr) return 1;
    {
        xdg_toplevel_listener toplevel_listener{};
        toplevel_listener.configure = &toplevel_configure;
        toplevel_listener.close = &toplevel_close;
        xdg_toplevel_add_listener(client.toplevel, &toplevel_listener, &client);
    }
    xdg_toplevel_set_app_id(client.toplevel, "fluido-phase0-present");
    xdg_toplevel_set_title(client.toplevel, "Fluido Phase 0 Present");
    wl_surface_commit(client.surface);  // initial commit without a buffer
    const bool got_configure = dispatch_until(client, client.configured, 5000);
    check(got_configure, "initial configure received and acknowledged");
    if (!got_configure) return 1;
    wl_display_roundtrip(client.display);

    const int width = client.conf_width > 0 ? client.conf_width : kDefaultWidth;
    const int height = client.conf_height > 0 ? client.conf_height : kDefaultHeight;
    std::printf("window buffer size: %dx%d (configure suggested %dx%d)\n", width, height, client.conf_width,
                client.conf_height);

    // Frame 1: known opaque image.
    {
        ShmBuffer buffer;
        if (!create_buffer(buffer, client, width, height, &fill_opaque_red)) {
            check(false, "create opaque shm buffer");
            return 1;
        }
        client.frame_done = false;
        wl_callback* callback = wl_surface_frame(client.surface);
        wl_callback_add_listener(callback, &kFrameListener, &client);
        wl_surface_attach(client.surface, buffer.buffer, 0, 0);
        wl_surface_damage(client.surface, 0, 0, width, height);
        wl_surface_commit(client.surface);
        const bool frame = dispatch_until(client, client.frame_done, 5000);
        check(frame, "frame callback after opaque frame");
        wl_callback_destroy(callback);
        wl_display_roundtrip(client.display);
        usleep(100 * 1000);
        if (!take_capture(capture_dir, "capture-1.png")) return 1;
    }

    // Frame 2: known premultiplied translucent image.
    {
        ShmBuffer buffer;
        if (!create_buffer(buffer, client, width, height, &fill_split)) {
            check(false, "create premultiplied shm buffer");
            return 1;
        }
        client.frame_done = false;
        wl_callback* callback = wl_surface_frame(client.surface);
        wl_callback_add_listener(callback, &kFrameListener, &client);
        wl_surface_attach(client.surface, buffer.buffer, 0, 0);
        wl_surface_damage(client.surface, 0, 0, width, height);
        wl_surface_commit(client.surface);
        const bool frame = dispatch_until(client, client.frame_done, 5000);
        check(frame, "frame callback after translucent frame");
        wl_callback_destroy(callback);
        wl_display_roundtrip(client.display);
        usleep(100 * 1000);
        if (!take_capture(capture_dir, "capture-2.png")) return 1;
    }

    // Frame 3: resize exercise with a smaller buffer.
    {
        ShmBuffer buffer;
        if (!create_buffer(buffer, client, width / 2, height / 2, &fill_opaque_red)) {
            check(false, "create resized shm buffer");
            return 1;
        }
        client.frame_done = false;
        wl_callback* callback = wl_surface_frame(client.surface);
        wl_callback_add_listener(callback, &kFrameListener, &client);
        wl_surface_attach(client.surface, buffer.buffer, 0, 0);
        wl_surface_damage(client.surface, 0, 0, width / 2, height / 2);
        wl_surface_commit(client.surface);
        const bool frame = dispatch_until(client, client.frame_done, 5000);
        check(frame, "frame callback after resized frame");
        wl_callback_destroy(callback);
        wl_display_roundtrip(client.display);
        usleep(100 * 1000);
        if (!take_capture(capture_dir, "capture-3.png")) return 1;
        // Absorb any configure the resize produced.
        dispatch_until(client, client.closed, 500);
    }

    std::printf("frame callbacks received: %d\n", client.frame_count);
    std::printf("observed surface preferred scale: %d\n", client.surface_scale);
    check(client.frame_count >= 3, "at least three frame callbacks (frame pacing)");
    check(!client.closed, "no close requested");

    // Clean teardown in protocol order: role objects first.
    xdg_toplevel_destroy(client.toplevel);
    xdg_surface_destroy(client.xds);
    wl_surface_destroy(client.surface);
    if (client.output != nullptr) wl_output_destroy(client.output);
    xdg_wm_base_destroy(client.wm_base);
    wl_shm_destroy(client.shm);
    wl_compositor_destroy(client.compositor);
    wl_registry_destroy(client.registry);
    wl_display_disconnect(client.display);
    check(true, "clean teardown");

    std::printf("wayland_present: %d failed step(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
