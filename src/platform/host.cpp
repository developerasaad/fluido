// Port of app.rs on SDL3: the event loop, the window surface, the clipboard,
// the input method and the frame pacing. See include/fluido/app.hpp.
//
// The event loop waits when nothing happens: SDL_WaitEventTimeout stands in
// for winit's ControlFlow, and a user event stands in for the EventLoopProxy
// the Waker pushes from other threads.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <thread>

#include <SDL3/SDL.h>

#include "accessibility/access_adapter.hpp"

#include <fluido/app.hpp>

#include "rendering/renderer.hpp"

namespace fluido {

namespace {

/// The frame timings trace, written to the file named by `FLUIDO_TRACE`
/// (the reference calls it `RUST_GLASS_TRACE`).
class Trace {
  public:
    explicit Trace(const char* path)
        : out_(std::fopen(path, "w")) {}

    ~Trace() {
        if (out_ != nullptr) {
            std::fclose(out_);
        }
    }

    bool ok() const { return out_ != nullptr; }

    void write(
        double time, float ui_ms, float encode_ms, std::optional<float> gpu_ms,
        float interval_ms, const FrameStats& g) {
        if (out_ == nullptr) {
            return;
        }
        char gpu[24];
        if (gpu_ms) {
            std::snprintf(gpu, sizeof(gpu), "%.2f", *gpu_ms);
        } else {
            std::snprintf(gpu, sizeof(gpu), "-");
        }
        std::fprintf(
            out_,
            "t=%.3f frame ui %.2f encode %.2f gpu %s interval %.1f ms, %u passes, "
            "%llu kpx redrawn, %llu kpx captured\n",
            time, ui_ms, encode_ms, gpu, interval_ms, g.passes,
            static_cast<unsigned long long>(g.redrawn_px / 1000),
            static_cast<unsigned long long>(g.captured_px / 1000));
        std::fflush(out_);
    }

  private:
    std::FILE* out_ = nullptr;
};

/// Maps an SDL key code to a widget key, as the reference maps winit's
/// logical keys.
std::optional<Key> map_key(SDL_Keycode code) {
    switch (code) {
        case SDLK_RETURN:
        case SDLK_KP_ENTER: return Key::Enter();
        case SDLK_ESCAPE: return Key::Escape();
        case SDLK_TAB: return Key::Tab();
        case SDLK_SPACE: return Key::Space();
        case SDLK_BACKSPACE: return Key::Backspace();
        case SDLK_DELETE: return Key::Delete();
        case SDLK_LEFT: return Key::Left();
        case SDLK_RIGHT: return Key::Right();
        case SDLK_UP: return Key::Up();
        case SDLK_DOWN: return Key::Down();
        case SDLK_HOME: return Key::Home();
        case SDLK_END: return Key::End();
        case SDLK_PAGEUP: return Key::PageUp();
        case SDLK_PAGEDOWN: return Key::PageDown();
        default: break;
    }
    if (code >= SDLK_A && code <= SDLK_Z) {
        return Key{Key::Kind::Char, static_cast<char>(code - SDLK_A + 'a')};
    }
    return std::nullopt;
}

Modifiers modifiers_of(SDL_Keymod mod) {
    Modifiers m;
    m.shift = (mod & SDL_KMOD_SHIFT) != 0;
    m.ctrl = (mod & SDL_KMOD_CTRL) != 0;
    m.alt = (mod & SDL_KMOD_ALT) != 0;
#if defined(__APPLE__)
    m.command = (mod & SDL_KMOD_GUI) != 0;
#else
    m.command = (mod & SDL_KMOD_CTRL) != 0;
#endif
    return m;
}

SDL_SystemCursor cursor_shape(Cursor cursor) {
    switch (cursor) {
        case Cursor::Pointer: return SDL_SYSTEM_CURSOR_POINTER;
        case Cursor::Text: return SDL_SYSTEM_CURSOR_TEXT;
        case Cursor::Grab: return SDL_SYSTEM_CURSOR_DEFAULT;
        case Cursor::ResizeHorizontal: return SDL_SYSTEM_CURSOR_EW_RESIZE;
        case Cursor::NotAllowed: return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
        case Cursor::Default: break;
    }
    return SDL_SYSTEM_CURSOR_DEFAULT;
}

/// Opens a web address with the system browser, after checking it is one.
void open_url(const std::string& url) {
    if (!(url.rfind("https://", 0) == 0 || url.rfind("http://", 0) == 0)) {
        return;
    }
#if defined(_WIN32)
    const std::string command = "start \"\" \"" + url + "\"";
#elif defined(__APPLE__)
    const std::string command = "open '" + url + "'";
#else
    const std::string command = "xdg-open '" + url + "'";
#endif
    const int r = std::system(command.c_str());
    (void)r;
}

/// A surface descriptor for the platform window, as Dawn's C API wants it.
/// On macOS the layer comes from SDL's metal view and is returned in
/// `layer_out`.
WGPUChainedStruct* surface_source(SDL_Window* window, void** layer_out) {
    const SDL_PropertiesID props = SDL_GetWindowProperties(window);
#if defined(_WIN32)
    (void)layer_out;
    static WGPUSurfaceSourceWindowsHWND hwnd{};
    hwnd.chain.sType = WGPUSType_SurfaceSourceWindowsHWND;
    hwnd.hwnd = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    return &hwnd.chain;
#elif defined(__APPLE__)
    // The window is drawn into through a metal layer of its content view.
    static WGPUSurfaceSourceMetalLayer layer{};
    layer.chain.sType = WGPUSType_SurfaceSourceMetalLayer;
    SDL_MetalView view = SDL_Metal_CreateView(window);
    layer.layer = SDL_Metal_GetLayer(view);
    *layer_out = view;  // the view keeps the layer alive
    return &layer.chain;
#else
    (void)layer_out;
    if (SDL_strcmp(SDL_GetCurrentVideoDriver(), "wayland") == 0) {
        static WGPUSurfaceSourceWaylandSurface wayland{};
        wayland.chain.sType = WGPUSType_SurfaceSourceWaylandSurface;
        wayland.display =
            SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
        wayland.surface =
            SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
        return &wayland.chain;
    }
    static WGPUSurfaceSourceXlibWindow xlib{};
    xlib.chain.sType = WGPUSType_SurfaceSourceXlibWindow;
    xlib.display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
    xlib.window = static_cast<std::uint64_t>(
        SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
    return &xlib.chain;
#endif
}

/// Everything that lives while the window does.
struct Live {
    SDL_Window* window = nullptr;
    Gpu gpu;
    WGPUSurface surface = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    WGPUTextureFormat format = WGPUTextureFormat_RGBA8Unorm;
    WGPUPresentMode present_mode = WGPUPresentMode_Fifo;
    Renderer renderer;
    Cursor cursor = Cursor::Default;
    SDL_Cursor* system_cursor = nullptr;
    /// Caret rectangle given to the input method, none while no field has
    /// focus.
    std::optional<Rect> ime;
    /// True while a text input method may compose in this window.
    bool text_input = false;

    Live(Gpu g, WGPUTextureFormat output_format)
        : gpu(std::move(g)), renderer(gpu, output_format) {}
};

struct HostState {
    App* app = nullptr;
    Context ctx;
    Options options;
    std::optional<Live> live;
    std::unique_ptr<AccessAdapter> access;
    std::vector<Event> events;
    std::chrono::steady_clock::time_point start;
    std::chrono::steady_clock::time_point last;
    FrameInfo info;
    bool redraw = true;
    bool was_animating = false;
    std::optional<std::chrono::steady_clock::time_point> wake_at;
    Peaks peaks;
    std::optional<Trace> trace;
    std::optional<bool> window_dark;
    std::uint32_t wake_event = 0;
    bool quit = false;
    std::string error;
    SDL_Keymod last_mods = 0;
};

void sync_window_theme(HostState& host) {
#if defined(_WIN32)
    if (!host.live) {
        return;
    }
    const bool dark = host.ctx.theme.dark;
    if (!host.options.title_bar_follows_theme || host.window_dark == dark) {
        return;
    }
    host.window_dark = dark;
    // A dark title bar on a dark theme, and the title bar colors of the
    // options. Windows 11 only; elsewhere the system draws the title bar.
    typedef long(WINAPI * DwmSetWindowAttributeFn)(
        void*, std::uint32_t, const void*, std::uint32_t);
    static DwmSetWindowAttributeFn set_attribute = [] {
        HMODULE dwm = GetModuleHandleW(L"dwmapi.dll");
        return dwm != nullptr
                   ? reinterpret_cast<DwmSetWindowAttributeFn>(
                         GetProcAddress(dwm, "DwmSetWindowAttribute"))
                   : nullptr;
    }();
    if (set_attribute == nullptr) {
        return;
    }
    void* hwnd = SDL_GetPointerProperty(
        SDL_GetWindowProperties(host.live->window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    if (hwnd == nullptr) {
        return;
    }
    const int on = dark ? 1 : 0;
    set_attribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &on, sizeof(on));
    if (host.options.title_bar_colors) {
        const Color c = (*host.options.title_bar_colors)[dark ? 1 : 0];
        const auto byte = [](float v) {
            return static_cast<std::uint32_t>(std::round(std::clamp(v, 0.0f, 1.0f) * 255.0f));
        };
        const std::uint32_t background = byte(c.b) << 16 | byte(c.g) << 8 | byte(c.r);
        set_attribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &background, sizeof(background));
        const std::uint32_t text = dark ? 0x00FFFFFFu : 0x00000000u;
        set_attribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof(text));
    }
#else
    (void)host;
#endif
}

/// Center the window on its monitor, smaller if it would not fit.
void fit_on_screen(SDL_Window* window, float ppp) {
    SDL_DisplayID display = SDL_GetDisplayForWindow(window);
    if (display == 0) {
        return;
    }
    const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(display);
    if (mode == nullptr) {
        return;
    }
    SDL_Rect bounds{};
    if (!SDL_GetDisplayUsableBounds(display, &bounds)) {
        return;
    }
    // Room for a taskbar or dock and the title bar.
    const float reserve = 96.0f * ppp;
    int w = 0;
    int h = 0;
    SDL_GetWindowSize(window, &w, &h);
    const int fit_w = std::min<int>(w, static_cast<int>(bounds.w - reserve / 4.0f));
    const int fit_h = std::min<int>(h, static_cast<int>(bounds.h - reserve));
    if (fit_w != w || fit_h != h) {
        SDL_SetWindowSize(window, fit_w, fit_h);
        w = fit_w;
        h = fit_h;
    }
    const int x = bounds.x + (bounds.w - w) / 2;
    const int y = bounds.y + (bounds.h - h) / 3;
    SDL_SetWindowPosition(window, x, y);
    (void)mode;
}

void configure_surface(Live& live) {
    int pixel_w = 0;
    int pixel_h = 0;
    SDL_GetWindowSizeInPixels(live.window, &pixel_w, &pixel_h);
    WGPUSurfaceConfiguration config{};
    config.device = live.gpu.device;
    config.format = live.format;
    config.usage = WGPUTextureUsage_RenderAttachment;
    config.alphaMode = WGPUCompositeAlphaMode_Opaque;
    config.width = static_cast<std::uint32_t>(std::max(pixel_w, 1));
    config.height = static_cast<std::uint32_t>(std::max(pixel_h, 1));
    config.presentMode = live.present_mode;
    wgpuSurfaceConfigure(live.surface, &config);
    live.width = config.width;
    live.height = config.height;
}

void frame(HostState& host) {
    if (!host.live) {
        return;
    }
    Live& live = *host.live;
    int pixel_w = 0;
    int pixel_h = 0;
    SDL_GetWindowSizeInPixels(live.window, &pixel_w, &pixel_h);
    if (pixel_w == 0 || pixel_h == 0) {
        return;
    }
    if (static_cast<std::uint32_t>(pixel_w) != live.width
        || static_cast<std::uint32_t>(pixel_h) != live.height) {
        configure_surface(live);
    }
    const auto now = std::chrono::steady_clock::now();
    float interval = 0.0f;
    if (host.was_animating) {
        interval = std::chrono::duration<float>(now - host.last).count() * 1000.0f;
        host.info.interval_ms = host.info.interval_ms == 0.0f
                                    ? interval
                                    : host.info.interval_ms * 0.9f + interval * 0.1f;
    }
    host.last = now;
    host.wake_at = std::nullopt;

    const auto& stats = live.renderer.poll_stats();
    host.ctx.apply_stats(stats);
    const float ppp = SDL_GetWindowDisplayScale(live.window);
    const Vec2 size = vec2(static_cast<float>(pixel_w), static_cast<float>(pixel_h)) / ppp;
    std::vector<Event> events = std::move(host.events);
    host.events.clear();
    const double time = std::chrono::duration<double>(now - host.start).count();
    const std::vector<Event>* event_list = &events;
    if (event_list->empty()) {
        static const std::vector<Event> none;
        event_list = &none;
    }
    run_ui(host.ctx, *host.app, host.info, size, ppp, time, *event_list);

    // The tree of this frame goes to the screen reader while one is
    // listening.
    if (host.ctx.accessibility() && host.access) {
        host.access->update(host.ctx.access_update(host.options.title));
    }

    // The input method follows the caret of the focused field.
    if (live.ime != host.ctx.ime_area) {
        if (host.ctx.ime_area) {
            if (!live.text_input) {
                SDL_StartTextInput(live.window);
                live.text_input = true;
            }
            const SDL_Rect area{
                static_cast<int>(host.ctx.ime_area->min.x),
                static_cast<int>(host.ctx.ime_area->min.y),
                static_cast<int>(std::max(host.ctx.ime_area->width(), 1.0f)),
                static_cast<int>(std::max(host.ctx.ime_area->height(), 1.0f))};
            SDL_SetTextInputArea(live.window, &area, 0);
        } else if (live.text_input) {
            SDL_StopTextInput(live.window);
            live.text_input = false;
        }
        live.ime = host.ctx.ime_area;
    }
    const auto ui_done = std::chrono::steady_clock::now();
    const auto smooth = [](float old, float in) {
        return old == 0.0f ? in : old * 0.9f + in * 0.1f;
    };
    const float ui_ms = std::chrono::duration<float>(ui_done - now).count() * 1000.0f;
    host.info.ui_ms = smooth(host.info.ui_ms, ui_ms);

    for (const ImageUpload& u : host.ctx.uploads()) {
        live.renderer.add_image(u.w, u.h, u.rgba.data());
    }
    host.ctx.uploads().clear();
    for (ImageId id : host.ctx.removed_images()) {
        live.renderer.remove_image(id);
    }
    host.ctx.removed_images().clear();
    live.renderer.upload_atlas(host.ctx.text);

    WGPUTextureView frame_view = nullptr;
    {
        WGPUSurfaceTexture surface_texture{};
        wgpuSurfaceGetCurrentTexture(live.surface, &surface_texture);
        switch (surface_texture.status) {
            case WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal:
            case WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal:
                frame_view = wgpuTextureCreateView(surface_texture.texture, nullptr);
                if (surface_texture.status
                    == WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
                    // Use it now, reconfigure on the next frame.
                    live.width = 0;
                }
                break;
            default:
                configure_surface(live);
                host.redraw = true;
                return;
        }
    }
    const auto enc = std::chrono::steady_clock::now();
    live.renderer.render(host.ctx.paint().data, frame_view,
                         static_cast<std::uint32_t>(pixel_w), static_cast<std::uint32_t>(pixel_h));
    wgpuSurfacePresent(live.surface);
    wgpuTextureViewRelease(frame_view);
    const float encode_ms = std::chrono::duration<float>(
                                std::chrono::steady_clock::now() - enc)
                                .count()
                            * 1000.0f;
    host.info.encode_ms = smooth(host.info.encode_ms, encode_ms);
    host.info.gpu = live.renderer.frame_stats;
    const FrameTimes last{
        ui_ms, encode_ms, host.info.gpu.gpu_ms_last, interval};
    host.info.last = last;
    host.info.peak = host.peaks.add(time, last);
    if (host.trace) {
        host.trace->write(time, ui_ms, encode_ms, host.info.gpu.gpu_ms_last, interval,
                          host.info.gpu);
    }

    if (live.cursor != host.ctx.cursor) {
        live.cursor = host.ctx.cursor;
        SDL_Cursor* next =
            SDL_CreateSystemCursor(cursor_shape(live.cursor));
        SDL_SetCursor(next);
        if (live.system_cursor != nullptr) {
            SDL_DestroyCursor(live.system_cursor);
        }
        live.system_cursor = next;
    }
    host.was_animating = host.ctx.wants_repaint();
    host.redraw = host.redraw || host.was_animating;
    if (const auto deadline = host.ctx.repaint_deadline()) {
        host.wake_at = host.start
                    + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                        std::chrono::duration<double>(std::max(*deadline, 0.0)));
    }
    sync_window_theme(host);
}

void run_commands(HostState& host) {
    for (HostCommand& c : host.ctx.host_commands) {
        switch (c.kind) {
            case HostCommand::Kind::Copy:
                SDL_SetClipboardText(c.text.c_str());
                break;
            case HostCommand::Kind::OpenUrl:
                open_url(c.text);
                break;
            case HostCommand::Kind::Close:
                host.quit = true;
                break;
            case HostCommand::Kind::Hide:
                if (host.live) {
                    SDL_HideWindow(host.live->window);
                }
                break;
            case HostCommand::Kind::Show:
                if (host.live) {
                    SDL_ShowWindow(host.live->window);
                    SDL_RestoreWindow(host.live->window);
                    SDL_RaiseWindow(host.live->window);
                    host.redraw = true;
                }
                break;
        }
    }
    host.ctx.host_commands.clear();
}

std::expected<void, std::string> create_live(HostState& host) {
    const Options& o = host.options;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return std::unexpected(std::string("cannot start the video system: ")
                               + SDL_GetError());
    }
    SDL_WindowFlags flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE
                          | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    // Shown after the first frame, so there is no flash.
    SDL_Window* window = SDL_CreateWindow(
        o.title.c_str(), static_cast<int>(o.size[0]), static_cast<int>(o.size[1]), flags);
    if (window == nullptr) {
        return std::unexpected(std::string("cannot open a window: ") + SDL_GetError());
    }
    SDL_SetWindowMinimumSize(
        window, static_cast<int>(o.min_size[0]), static_cast<int>(o.min_size[1]));
    if (o.icon) {
        SDL_Surface* icon = SDL_CreateSurfaceFrom(
            static_cast<int>(o.icon->width), static_cast<int>(o.icon->height),
            SDL_PIXELFORMAT_RGBA8888, const_cast<std::uint8_t*>(o.icon->rgba.data()),
            static_cast<int>(o.icon->width * 4));
        SDL_SetWindowIcon(window, icon);
        SDL_DestroySurface(icon);
    }
    host.wake_event = SDL_RegisterEvents(1);

    fit_on_screen(window, SDL_GetWindowDisplayScale(window));

    Gpu gpu = Gpu::make_instance();
    void* metal_view = nullptr;
    WGPUSurfaceDescriptor surface_desc{};
    surface_desc.nextInChain = surface_source(window, &metal_view);
    WGPUSurface surface = wgpuInstanceCreateSurface(gpu.instance, &surface_desc);
    if (surface == nullptr) {
        return std::unexpected(std::string("cannot draw to the window"));
    }
    auto ok = gpu.request_device(surface, o.low_power);
    if (!ok) {
        return std::unexpected(ok.error());
    }

    WGPUTextureFormat format = WGPUTextureFormat_RGBA8Unorm;
    {
        WGPUSurfaceCapabilities caps{};
        wgpuSurfaceGetCapabilities(surface, gpu.adapter, &caps);
        for (std::size_t i = 0; i < caps.formatCount; ++i) {
            if (caps.formats[i] == WGPUTextureFormat_BGRA8Unorm
                || caps.formats[i] == WGPUTextureFormat_RGBA8Unorm) {
                format = caps.formats[i];
                break;
            }
        }
        wgpuSurfaceCapabilitiesFreeMembers(caps);
    }
    host.live.emplace(std::move(gpu), format);
    Live& live = *host.live;
    live.window = window;
    live.surface = surface;
    live.format = format;
    live.present_mode =
        o.vsync ? WGPUPresentMode_Fifo : WGPUPresentMode_Immediate;
    configure_surface(live);
    (void)metal_view;  // the view keeps the layer alive while the window lives
    // The native accessibility adapter of this platform, bound to the
    // window. It turns screen reader requests into input events.
    SDL_PropertiesID props = SDL_GetWindowProperties(window);
#if defined(_WIN32)
    void* native = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#elif defined(__APPLE__)
    void* native = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
#else
    void* native = nullptr;
#endif
    host.access = AccessAdapter::create(window, native);
    return {};
}

/// Handles one SDL event. Returns false when it changed nothing.
bool window_event(HostState& host, const SDL_Event& ev) {
    if (!host.live) {
        return false;
    }
    Live& live = *host.live;
    const float ppp = SDL_GetWindowDisplayScale(live.window);
    switch (ev.type) {
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            if (host.app->close_requested(host.ctx)) {
                host.quit = true;
            }
            return false;
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            return true;
        case SDL_EVENT_WINDOW_MINIMIZED:
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_EXPOSED:
            return true;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            host.events.push_back(Event::focus(true));
            return true;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            host.events.push_back(Event::focus(false));
            return true;
        case SDL_EVENT_MOUSE_MOTION:
            if (ev.motion.windowID == SDL_GetWindowID(live.window)) {
                host.events.push_back(
                    Event::pointer_moved(vec2(ev.motion.x, ev.motion.y)));
                return true;
            }
            return false;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            if (ev.button.windowID != SDL_GetWindowID(live.window)) {
                return false;
            }
            const bool pressed = ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            if (ev.button.button == SDL_BUTTON_LEFT) {
                host.events.push_back(
                    pressed ? Event::pointer_down() : Event::pointer_up());
            } else if (ev.button.button == SDL_BUTTON_RIGHT && pressed) {
                host.events.push_back(Event::secondary_down());
            } else {
                return false;
            }
            return true;
        }
        case SDL_EVENT_MOUSE_WHEEL: {
            if (ev.wheel.windowID != SDL_GetWindowID(live.window)) {
                return false;
            }
            // Whole lines arrive as small values, pixel deltas as large ones.
            const float x = ev.wheel.x;
            const float y = ev.wheel.y;
            const Vec2 d = std::abs(x) <= 3.0f && std::abs(y) <= 3.0f
                               ? vec2(x, y) * 56.0f
                               : vec2(x, y);
            host.events.push_back(Event::scroll(d));
            return true;
        }
        case SDL_EVENT_KEY_DOWN: {
            const Modifiers m = modifiers_of(
                static_cast<SDL_Keymod>(ev.key.mod));
            if (m != modifiers_of(host.last_mods)) {
                host.events.push_back(Event::modifiers(m));
            }
            host.last_mods = static_cast<SDL_Keymod>(ev.key.mod);
            const auto k = map_key(ev.key.key);
            if (k) {
                if (k->kind == Key::Kind::Char && k->ch == 'v' && m.command) {
                    char* text = SDL_GetClipboardText();
                    if (text != nullptr && text[0] != '\0') {
                        host.events.push_back(Event::paste(text));
                    }
                    SDL_free(text);
                } else {
                    host.events.push_back(Event::key(*k));
                }
            }
            return true;
        }
        case SDL_EVENT_KEY_UP:
            host.last_mods = static_cast<SDL_Keymod>(ev.key.mod);
            return false;
        case SDL_EVENT_TEXT_INPUT: {
            const Modifiers m = modifiers_of(host.last_mods);
            if (!m.command) {
                host.events.push_back(Event::text(ev.text.text));
            }
            return true;
        }
        case SDL_EVENT_TEXT_EDITING:
            if (ev.edit.text[0] == '\0') {
                host.events.push_back(Event::preedit(std::string(), std::nullopt));
            } else {
                host.events.push_back(Event::preedit(
                    ev.edit.text,
                    std::make_pair(
                        static_cast<std::size_t>(ev.edit.start),
                        static_cast<std::size_t>(ev.edit.start + ev.edit.length))));
            }
            return true;
        case SDL_EVENT_DROP_FILE: {
            const std::string path = ev.drop.data != nullptr ? ev.drop.data : "";
            SDL_free(const_cast<char*>(ev.drop.data));
            if (!path.empty()) {
                host.app->file_dropped(host.ctx, path);
            }
            return true;
        }
        default:
            break;
    }
    if (ev.type == SDL_EVENT_USER && ev.user.code == static_cast<int>(host.wake_event)) {
        host.redraw = true;
        return false;
    }
    return false;
}

}  // namespace

FrameTimes Peaks::add(double time, const FrameTimes& t) {
    frames_.emplace_back(time, t);
    while (!frames_.empty() && time - frames_.front().first > 2.0) {
        frames_.erase(frames_.begin());
    }
    FrameTimes out;
    for (const auto& [_, f] : frames_) {
        out.ui_ms = std::max(out.ui_ms, f.ui_ms);
        out.encode_ms = std::max(out.encode_ms, f.encode_ms);
        out.gpu_ms = out.gpu_ms ? (f.gpu_ms ? std::max(*out.gpu_ms, *f.gpu_ms) : out.gpu_ms)
                                : f.gpu_ms;
        out.interval_ms = std::max(out.interval_ms, f.interval_ms);
    }
    return out;
}

void run_ui(
    Context& ctx,
    App& app,
    const FrameInfo& info,
    const Vec2& size,
    float ppp,
    double time,
    const std::vector<Event>& events) {
    ctx.begin_frame(size, ppp, time, events);
    app.update(ctx, info);
    ctx.end_frame();
    int tries = 0;
    while (ctx.wants_relayout() && tries < 3) {
        ++tries;
        static const std::vector<Event> none;
        ctx.begin_frame(size, ppp, time, none);
        app.update(ctx, info);
        ctx.end_frame();
    }
    if (ctx.wants_relayout()) {
        ctx.request_repaint();
    }
}

struct NativeWindow::Impl {
    void* window = nullptr;
};

NativeWindow NativeWindow::wrap_host_window(void* window) {
    auto impl = std::make_unique<Impl>();
    impl->window = window;
    return NativeWindow(std::move(impl));
}

NativeWindow::NativeWindow() = default;
NativeWindow::~NativeWindow() = default;
NativeWindow::NativeWindow(NativeWindow&&) noexcept = default;
NativeWindow& NativeWindow::operator=(NativeWindow&&) noexcept = default;
NativeWindow::NativeWindow(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}

void* NativeWindow::sdl_window() const {
    return impl_ ? impl_->window : nullptr;
}

void* NativeWindow::native_handle() const {
    if (!impl_ || impl_->window == nullptr) {
        return nullptr;
    }
    SDL_Window* window = static_cast<SDL_Window*>(impl_->window);
    const SDL_PropertiesID props = SDL_GetWindowProperties(window);
#if defined(_WIN32)
    return SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#elif defined(__APPLE__)
    return SDL_GetPointerProperty(props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
#else
    if (SDL_strcmp(SDL_GetCurrentVideoDriver(), "wayland") == 0) {
        return SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
    }
    return reinterpret_cast<void*>(
        static_cast<std::uintptr_t>(
            SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0)));
#endif
}

std::expected<void, std::string> run(Options options, App& app) {
    HostState host;
    host.app = &app;
    host.options = std::move(options);
    host.start = std::chrono::steady_clock::now();
    host.last = host.start;
    if (const char* trace_path = std::getenv("FLUIDO_TRACE")) {
        host.trace.emplace(trace_path);
    }

    auto live = create_live(host);
    if (!live) {
        SDL_Quit();
        return std::unexpected(live.error());
    }
    Live& l = *host.live;
    {
        NativeWindow window = NativeWindow::wrap_host_window(l.window);
        app.window_created(window);
    }
    app.setup(host.ctx);
    host.ctx.set_waker(Waker(std::make_shared<std::function<void()>>(
        [window = l.window, event = host.wake_event]() {
            SDL_Event ev{};
            ev.type = SDL_EVENT_USER;
            ev.user.code = static_cast<int>(event);
            SDL_PushEvent(&ev);
        })));
    frame(host);
    if (host.options.visible) {
        SDL_ShowWindow(l.window);
    }
    host.redraw = true;
    run_commands(host);

    while (!host.quit) {
        // The screen reader talks to the adapter outside SDL; dispatch its
        // messages, turn its requests into input and follow activation.
        if (host.access) {
            std::vector<Event> access_events;
            const bool active = host.access->poll(access_events);
            if (!access_events.empty()) {
                host.events.insert(
                    host.events.end(), access_events.begin(), access_events.end());
                host.redraw = true;
            }
            if (active != host.ctx.accessibility()) {
                host.ctx.set_accessibility(active);
                host.redraw = true;
            }
        }
        if (host.redraw) {
            SDL_Event ev{};
            while (SDL_PollEvent(&ev)) {
                if (window_event(host, ev)) {
                    host.redraw = true;
                }
                run_commands(host);
                if (host.quit) {
                    break;
                }
            }
            if (host.quit) {
                break;
            }
            host.redraw = false;
            frame(host);
            continue;
        }
        // Nothing to draw: wait for input, a wake-up or a deadline.
        int timeout = -1;
        const auto now = std::chrono::steady_clock::now();
        if (host.wake_at && *host.wake_at <= now) {
            host.wake_at = std::nullopt;
            host.redraw = true;
            continue;
        }
        if (host.wake_at) {
            const auto ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(*host.wake_at - now)
                    .count();
            timeout = static_cast<int>(std::clamp<long long>(ms, 0, 1000));
        }
        if (host.live && host.live->renderer.stats_pending()) {
            // Measurements may still be on their way.
            const auto& stats = host.live->renderer.poll_stats();
            if (host.ctx.apply_stats(stats)) {
                host.redraw = true;
                continue;
            }
            timeout = std::min(timeout < 0 ? 8 : timeout, 8);
        }
        // While a screen reader is connected, its queries still need
        // answering when nothing else happens.
        if (host.ctx.accessibility() && host.access) {
            timeout = std::min(timeout < 0 ? 15 : timeout, 15);
        }
        SDL_Event ev{};
        if (SDL_WaitEventTimeout(&ev, timeout)) {
            if (window_event(host, ev)) {
                host.redraw = true;
            }
        }
        run_commands(host);
    }
    if (host.error.empty() && host.quit && host.live) {
        // The window is gone; the surface with it.
        wgpuSurfaceRelease(host.live->surface);
    }
    host.live.reset();
    SDL_Quit();
    if (host.error.empty()) {
        return {};
    }
    return std::unexpected(host.error);
}

}  // namespace fluido
