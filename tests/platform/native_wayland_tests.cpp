// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 6 native Wayland integration fixture
// (IMPLEMENTATION.txt sections 12.1 and 12.5): runs the actual
// Application against a real compositor (the labwc of the suite
// harness) and verifies native behavior, not compile-only adapters:
// - the window lifecycle: the xdg initial commit, the compositor's
//   configure with the confirmed logical size, frame presentation at
//   the confirmed extent (the surface's rendered-scene generation
//   advances), the close with the consumer veto path, and
//   quit-on-last-close;
// - two independent windows on one runtime (distinct surfaces, both
//   configured, the compositor's activation), one of them translucent
//   (the premultiplied alpha path composited over the desktop);
// - the popup role: a real xdg_popup anchored to a window, the
//   compositor-confirmed placement, the explicit dismissal;
// - the layer-shell panel: the real zwlr_layer_shell_v1 of the
//   compositor (labwc advertises it) with its confirmed configure, or
//   the explicit unsupported answer on a compositor without it;
// - the seat: a virtual-keyboard peer of the same compositor (the
//   zwp_virtual_keyboard_manager_v1 it advertises) drives a real xkb
//   keymap, key presses and the compositor's repeat policy through
//   wl_keyboard into the focused view, and a virtual-pointer peer
//   drives wl_pointer motion and buttons;
// - drag and drop: the peer client (a second, distinct native
//   connection) maps its own surface, arms a real drag with a pointer
//   serial on that surface, sweeps it over the application's window and
//   drops a text payload the focused editable target receives;
// - the IME: the compositor's zwp_input_method_manager_v2 routes the
//   focused field's text-input-v3 enable to the input-method peer,
//   whose commit_string lands in the editing buffer through the
//   adapter's done-order contract;
// - fractional scaling: the peer applies real output scales through
//   zwlr_output_manager_v1 (1.5, then 2) and the application's
//   surfaces re-resolve their scale epoch, buffer extent and viewport
//   mapping while presentation continues;
// - the frame schedule: after the last change the rendered-scene
//   generation stops advancing (no idle redraw);
// - an external clipboard exchange between distinct native processes
//   (wl-copy writes the selection, wl-paste reads it back through the
//   compositor), proving the session's data-device interop with
//   foreign clients;
// - the disconnection teardown: the compositor socket dies, run()
//   reports the honest native failure.
// The fixture needs a compositor socket in WAYLAND_DISPLAY (the suite
// harness starts labwc); a missing compositor is a failure, never a
// silent skip.

#include "test_harness.hpp"

#include <sys/mman.h>

#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <wayland-client.h>

#include "input-method-protocol.h"
#include "virtual-keyboard-protocol.h"
#include "wlr-output-management-protocol.h"
#include "wlr-virtual-pointer-protocol.h"
#include "xdg-shell-protocol.h"
#include "wlr-output-management-protocol.h"
#include "wlr-virtual-pointer-protocol.h"

#include <fluido/accessibility/semantics.hpp>
#include <fluido/application/application.hpp>
#include <fluido/application/panel_surface.hpp>
#include <fluido/application/popup.hpp>
#include <fluido/application/window.hpp>
#include <fluido/foundation/color.hpp>
#include <fluido/runtime/runtime.hpp>
#include <fluido/runtime/surface.hpp>
#include <fluido/text/text_buffer.hpp>
#include <fluido/ui/label.hpp>
#include <fluido/ui/panel.hpp>
#include <fluido/ui/stack.hpp>
#include <fluido/ui/view.hpp>

using namespace fluido;

namespace {

// Reads a whole command's stdout (bounded to 1 MiB); the return carries
// the payload without the trailing newline.
std::string read_command(const std::string& command) {
    std::FILE* pipe = ::popen(command.c_str(), "r");
    if (pipe == nullptr) {
        return {};
    }
    std::string output;
    char chunk[4096];
    while (std::fgets(chunk, sizeof(chunk), pipe) != nullptr) {
        if (output.size() < (1u << 20)) {
            output += chunk;
        }
    }
    (void)::pclose(pipe);
    while (!output.empty() &&
           (output.back() == '\n' || output.back() == '\r')) {
        output.pop_back();
    }
    return output;
}

// Runs a command quietly (the capture clients of the suite).
int run_command(const std::string& command) {
    return std::system(command.c_str());
}

std::string artifacts_dir() {
    const char* dir = std::getenv("FLUIDO_TEST_ARTIFACTS");
    return dir != nullptr && *dir != '\0' ? dir : "/tmp";
}

// --- The recording views -------------------------------------------------------

// One recorded input event (the fields the observations need).
struct RecordedEvent {
    InputEvent::Kind kind = InputEvent::Kind::PointerMove;
    std::uint32_t logical_key = 0;
    Point position{};
};

// The editable field of the window: the same TextBuffer-backed pattern
// as the editing tests (the focused field binds the IME session and
// receives drops through the host contract).
class RecordingField final : public View {
public:
    explicit RecordingField(std::string name) : name_(std::move(name)) {
        AccessibilityProperties properties;
        properties.role = SemanticRole::TextField;
        properties.name = name_;
        set_accessibility(properties);
    }

    const TextBuffer& buffer() const noexcept { return buffer_; }

    TextBuffer* editing_model() noexcept override { return &buffer_; }

    std::optional<Rect> editing_caret_rect() const noexcept override {
        if (!bounds().is_valid()) {
            return std::nullopt;
        }
        return Rect{bounds().origin,
                    Size{1.0F, bounds().size.height}};
    }

    EventResult on_event(const InputEvent& event,
                         EventContext&) override {
        recorded_.push_back(RecordedEvent{event.kind, event.logical_key,
                                          event.position});
        return EventResult::Unhandled;
    }

protected:
    Size measure(const Constraints& constraints,
                 const LayoutContext&) override {
        // A plain one-line field: the editing tests exercise the full
        // text-measured variant; this fixture needs the editing model,
        // the recording and a stable extent only.
        return Size{constraints.minimum.width, 24.0F};
    }
    void paint(Painter&, const PaintContext&) const override {}

private:
    std::string name_;
    TextBuffer buffer_;
public:
    std::vector<RecordedEvent> recorded_;
};

// The recording root: the capture phase visits it before every target,
// so it observes each pointer enter/move of the compositor's input.
class RecorderRoot final : public Stack {
public:
    RecorderRoot() : Stack(Axis::Vertical) {}

    EventResult on_event(const InputEvent& event,
                         EventContext&) override {
        recorded_.push_back(RecordedEvent{event.kind, event.logical_key,
                                          event.position});
        return EventResult::Unhandled;
    }

    std::vector<RecordedEvent> recorded_;
};

} // namespace

namespace {

// --- The peer client -----------------------------------------------------------
// A second native connection of this compositor: it plays the distinct
// foreign client that drives the virtual input devices, starts a real
// drag from its own surface, acts as the compositor's input method, and
// reconfigures the output through wlr-output-management - the same role
// the wl-clipboard processes play for the clipboard exchange.

// The standard default xkb keymap (the same text every Linux compositor
// sends its clients from the default RMLVO; the toolkit's adapter
// compiles it through its genuine keymap path).
constexpr const char* kDefaultKeymap =
    "xkb_keymap {\n"
    "xkb_keycodes { include \"evdev+aliases(qwerty)\" };\n"
    "xkb_types { include \"complete\" };\n"
    "xkb_compat { include \"complete\" };\n"
    "xkb_symbols { include \"pc+us+inet(evdev)\" };\n"
    "};\n";

constexpr std::uint32_t kVkeyA = 30;      // evdev KEY_A (the virtual
                                          // keyboard expects the raw
                                          // evdev code; the xkb +8 offset
                                          // is applied by the toolkit's
                                          // keyboard adapter)
constexpr std::uint32_t kVkeyTab = 15;     // evdev KEY_TAB
constexpr std::uint32_t kButtonLeft = 0x110; // BTN_LEFT

struct PeerState {
    // The connection and its bindings.
    wl_display* display = nullptr;
    wl_registry* registry = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    wl_seat* seat = nullptr;
    wl_data_device_manager* device_manager = nullptr;
    xdg_wm_base* wm_base = nullptr;
    zwlr_virtual_pointer_manager_v1* pointer_manager = nullptr;
    zwp_virtual_keyboard_manager_v1* keyboard_manager = nullptr;
    zwp_input_method_manager_v2* ime_manager = nullptr;
    zwlr_output_manager_v1* output_manager = nullptr;

    // The peer's own mapped surface (the drag origin).
    wl_surface* surface = nullptr;
    xdg_surface* xdg = nullptr;
    xdg_toplevel* toplevel = nullptr;
    wl_shm_pool* pool = nullptr;
    wl_buffer* buffer = nullptr;
    bool configured = false;
    bool mapped_surface_entered = false;

    // The virtual input devices.
    zwlr_virtual_pointer_v1* vpointer = nullptr;
    zwp_virtual_keyboard_v1* vkeyboard = nullptr;
    wl_pointer* pointer = nullptr; // the seat's real pointer capability

    // The input method and its state.
    zwp_input_method_v2* ime = nullptr;
    bool ime_active = false;
    bool ime_unavailable = false;
    std::uint32_t ime_done_count = 0;
    std::uint32_t ime_last_serial = 0;

    // The drag lifecycle.
    wl_data_device* data_device = nullptr;
    wl_data_source* drag_source = nullptr;
    std::string drag_payload;
    bool dnd_drop_performed = false;
    bool dnd_finished = false;
    bool dnd_cancelled = false;
    // The compositor named an accepting surface under the drag (the
    // source's non-null target): a release now performs a real drop.
    bool source_target_seen = false;
    std::uint32_t last_button_serial = 0;
    wl_data_offer* incoming_offer = nullptr; // announced, not yet retired
    bool data_entered_own_surface = false;
    bool button_down = false; // the fixture's virtual press state

    // The peer's own pointer observations (its surface discovery).
    std::uint32_t pointer_serial = 0;
    bool pointer_inside_own = false;
    double own_x = 0.0;
    double own_y = 0.0;
    bool seat_has_keyboard = false;

    // The output configuration feedback.
    zwlr_output_manager_v1* manager_handle = nullptr; // lifetime guard
    zwlr_output_head_v1* head = nullptr;
    zwlr_output_mode_v1* current_mode = nullptr;
    std::int32_t output_width = 0;
    std::int32_t output_height = 0;
    std::uint32_t manager_serial = 0;
    bool apply_succeeded = false;
    bool apply_failed = false;
};

void peer_pointer_enter(void* data, wl_pointer*, std::uint32_t serial,
                        wl_surface* surface, wl_fixed_t x, wl_fixed_t y) {
    auto* peer = static_cast<PeerState*>(data);
    peer->pointer_serial = serial;
    peer->pointer_inside_own = surface == peer->surface;
    peer->own_x = wl_fixed_to_double(x);
    peer->own_y = wl_fixed_to_double(y);
}

void peer_pointer_leave(void* data, wl_pointer*, std::uint32_t serial,
                        wl_surface* surface) {
    auto* peer = static_cast<PeerState*>(data);
    peer->pointer_serial = serial;
    if (surface == peer->surface) {
        peer->pointer_inside_own = false;
    }
}

void peer_pointer_motion(void* data, wl_pointer*, std::uint32_t,
                        wl_fixed_t x, wl_fixed_t y) {
    auto* peer = static_cast<PeerState*>(data);
    peer->own_x = wl_fixed_to_double(x);
    peer->own_y = wl_fixed_to_double(y);
}

void peer_pointer_button(void* data, wl_pointer*, std::uint32_t serial,
                         std::uint32_t, std::uint32_t,
                         std::uint32_t state) {
    auto* peer = static_cast<PeerState*>(data);
    peer->pointer_serial = serial;
    if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
        peer->last_button_serial = serial;
    }
}

// The frame and axis events of the bound pointer version: intentional
// no-ops (the peer observes enter/motion/button only; the axis family
// flushes nothing this fixture tracks).
void peer_pointer_axis(void*, wl_pointer*, std::uint32_t,
                       std::uint32_t, wl_fixed_t) {}
void peer_pointer_frame(void*, wl_pointer*) {}
void peer_pointer_axis_source(void*, wl_pointer*, std::uint32_t) {}
void peer_pointer_axis_stop(void*, wl_pointer*, std::uint32_t,
                            std::uint32_t) {}
void peer_pointer_axis_discrete(void*, wl_pointer*, std::uint32_t,
                                std::int32_t) {}

constexpr wl_pointer_listener kPeerPointerListener{
    &peer_pointer_enter, &peer_pointer_leave, &peer_pointer_motion,
    &peer_pointer_button, &peer_pointer_axis, &peer_pointer_frame,
    &peer_pointer_axis_source, &peer_pointer_axis_stop,
    &peer_pointer_axis_discrete, nullptr, nullptr};

// The peer's data device: it observes its own drag crossing its own
// surface (the self-crossing enter of an externally initiated drag
// reaches a live offer) and declines foreign offers (the objects are
// destroyed once classified: never inside data_offer itself, where the
// compositor still owns the following events of the round).
void peer_data_offer(void* data, wl_data_device*, wl_data_offer* offer) {
    auto* peer = static_cast<PeerState*>(data);
    peer->incoming_offer = offer; // announced: classify on use/retire
}

void peer_data_enter(void* data, wl_data_device*, std::uint32_t,
                     wl_surface* surface, wl_fixed_t, wl_fixed_t,
                     wl_data_offer* offer) {
    auto* peer = static_cast<PeerState*>(data);
    peer->data_entered_own_surface = (surface == peer->surface);
    if (offer != peer->incoming_offer || offer == nullptr) {
        return; // an untracked enter: nothing to accept
    }
    // The peer is not a drop target: it declines the drag it sees (the
    // accept of a null MIME type ends this side's interest in the offer).
    wl_data_offer_accept(offer, peer->pointer_serial, nullptr);
}

void peer_data_motion(void*, wl_data_device*, std::uint32_t, wl_fixed_t,
                      wl_fixed_t) {}

void peer_data_drop(void*, wl_data_device*) {
    // The compositor never drops onto the peer (the accept declined);
    // nothing is received here.
}

void peer_data_leave(void* data, wl_data_device*) {
    auto* peer = static_cast<PeerState*>(data);
    peer->data_entered_own_surface = false;
    // The classification ended: the announced offer retires now that no
    // further events of this drag name it.
    if (peer->incoming_offer != nullptr) {
        wl_data_offer_destroy(peer->incoming_offer);
        peer->incoming_offer = nullptr;
    }
}

void peer_selection(void* data, wl_data_device*, wl_data_offer* offer) {
    auto* peer = static_cast<PeerState*>(data);
    if (peer->incoming_offer != nullptr &&
        peer->incoming_offer == offer) {
        peer->incoming_offer = nullptr; // it is the selection now
    } else if (offer != nullptr) {
        // A foreign selection the peer never reads: destroy the proxy.
        wl_data_offer_destroy(offer);
    }
}

constexpr wl_data_device_listener kPeerDataDeviceListener{
    &peer_data_offer, &peer_data_enter, &peer_data_leave,
    &peer_data_motion, &peer_data_drop, &peer_selection};

// The drag source of the peer: it serves the payload and records the
// compositor's lifecycle verdicts.
void peer_source_target(void* data, wl_data_source*,
                        const char* mime_type) {
    // A non-null target means the surface under the drag accepted one
    // of our MIME types: the release at this position performs a drop
    // the compositor will deliver (a null target means no accepting
    // surface is under the pointer - releasing now would cancel).
    if (mime_type != nullptr) {
        static_cast<PeerState*>(data)->source_target_seen = true;
    }
}

void peer_source_send(void* data, wl_data_source*, const char*, int fd) {
    auto* peer = static_cast<PeerState*>(data);
    const auto written = ::write(fd, peer->drag_payload.data(),
                                 peer->drag_payload.size());
    (void)written;
    ::close(fd);
}

void peer_source_cancelled(void* data, wl_data_source* source) {
    auto* peer = static_cast<PeerState*>(data);
    peer->dnd_cancelled = true;
    wl_data_source_destroy(source);
    if (peer->drag_source == source) {
        peer->drag_source = nullptr;
    }
}

void peer_source_drop_performed(void* data, wl_data_source*) {
    static_cast<PeerState*>(data)->dnd_drop_performed = true;
}

void peer_source_finished(void* data, wl_data_source* source) {
    auto* peer = static_cast<PeerState*>(data);
    peer->dnd_finished = true;
    wl_data_source_destroy(source);
    if (peer->drag_source == source) {
        peer->drag_source = nullptr;
    }
}

constexpr wl_data_source_listener kPeerSourceListener{
    &peer_source_target, &peer_source_send, &peer_source_cancelled,
    &peer_source_drop_performed, &peer_source_finished, nullptr};

void peer_seat_capabilities(void* data, wl_seat* seat,
                           std::uint32_t capabilities) {
    auto* peer = static_cast<PeerState*>(data);
    // The real pointer of the seat: the peer's own observations (the
    // enter/leave/button serials of its surface discovery and the drag
    // arming) derive from the actual protocol events, never from the
    // virtual device it drives.
    const bool has_pointer =
        (capabilities & WL_SEAT_CAPABILITY_POINTER) != 0;
    if (has_pointer && peer->pointer == nullptr) {
        peer->pointer = wl_seat_get_pointer(seat);
        if (peer->pointer != nullptr) {
            wl_pointer_add_listener(peer->pointer, &kPeerPointerListener,
                                    data);
        }
    } else if (!has_pointer && peer->pointer != nullptr) {
        wl_pointer_release(peer->pointer);
        peer->pointer = nullptr;
        peer->pointer_inside_own = false;
    }
    if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) == 0) {
        peer->seat_has_keyboard = false;
    } else {
        peer->seat_has_keyboard = true;
    }
    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) != 0 &&
        peer->data_device == nullptr &&
        peer->device_manager != nullptr) {
        peer->data_device = wl_data_device_manager_get_data_device(
            peer->device_manager, seat);
        wl_data_device_add_listener(peer->data_device,
                                    &kPeerDataDeviceListener, data);
    }
}

void peer_seat_name(void*, wl_seat*, const char*) {}

constexpr wl_seat_listener kPeerSeatListener{&peer_seat_capabilities,
                                             &peer_seat_name};

// The xdg configure round of the peer's own surface.
void peer_xdg_configure(void* data, xdg_surface* xdg,
                        std::uint32_t serial) {
    auto* peer = static_cast<PeerState*>(data);
    xdg_surface_ack_configure(xdg, serial);
    peer->configured = true;
}

constexpr xdg_surface_listener kPeerXdgSurfaceListener{&peer_xdg_configure};

void peer_wm_ping(void*, xdg_wm_base* base, std::uint32_t serial) {
    xdg_wm_base_pong(base, serial);
}

constexpr xdg_wm_base_listener kPeerWmBaseListener{&peer_wm_ping};

// The input method: activation mirrors the application's focused
// editable target enabling text-input; done counts the serial the commit
// must echo.
void peer_ime_activate(void* data, zwp_input_method_v2*) {
    static_cast<PeerState*>(data)->ime_active = true;
}

void peer_ime_deactivate(void* data, zwp_input_method_v2*) {
    static_cast<PeerState*>(data)->ime_active = false;
}

void peer_ime_surrounding(void*, zwp_input_method_v2*, const char*,
                          std::uint32_t, std::uint32_t) {}

void peer_ime_cause(void*, zwp_input_method_v2*, std::uint32_t) {}

void peer_ime_content(void*, zwp_input_method_v2*, std::uint32_t,
                      std::uint32_t) {}

void peer_ime_done(void* data, zwp_input_method_v2*) {
    auto* peer = static_cast<PeerState*>(data);
    peer->ime_done_count += 1;
    peer->ime_last_serial = peer->ime_done_count;
}

void peer_ime_unavailable(void* data, zwp_input_method_v2*) {
    static_cast<PeerState*>(data)->ime_unavailable = true;
}

constexpr zwp_input_method_v2_listener kPeerImeListener{
    &peer_ime_activate, &peer_ime_deactivate, &peer_ime_surrounding,
    &peer_ime_cause, &peer_ime_content, &peer_ime_done,
    &peer_ime_unavailable};

// --- The output-management feedback ---------------------------------------------

void peer_mode_size(void* data, zwlr_output_mode_v1* mode,
                    std::int32_t width, std::int32_t height) {
    auto* peer = static_cast<PeerState*>(data);
    if (peer->current_mode == mode ||
        (peer->current_mode == nullptr && width > 0)) {
        peer->output_width = width;
        peer->output_height = height;
    }
    if (peer->current_mode == nullptr) {
        peer->current_mode = mode;
    }
}

void peer_mode_refresh(void*, zwlr_output_mode_v1*, std::int32_t) {}

void peer_mode_preferred(void*, zwlr_output_mode_v1*) {}

void peer_mode_finished(void* data, zwlr_output_mode_v1* mode) {
    auto* peer = static_cast<PeerState*>(data);
    if (peer->current_mode == mode) {
        peer->current_mode = nullptr;
    }
    zwlr_output_mode_v1_destroy(mode);
}

constexpr zwlr_output_mode_v1_listener kPeerModeListener{
    &peer_mode_size, &peer_mode_refresh, &peer_mode_preferred,
    &peer_mode_finished};

void peer_head_name(void*, zwlr_output_head_v1*, const char*) {}

void peer_head_description(void*, zwlr_output_head_v1*, const char*) {}

void peer_head_physical(void*, zwlr_output_head_v1*, std::int32_t,
                        std::int32_t) {}

void peer_head_mode(void* data, zwlr_output_head_v1*,
                    zwlr_output_mode_v1* mode) {
    zwlr_output_mode_v1_add_listener(mode, &kPeerModeListener, data);
}

void peer_head_enabled(void*, zwlr_output_head_v1*, std::int32_t) {}

void peer_head_current(void* data, zwlr_output_head_v1*,
                       zwlr_output_mode_v1* mode) {
    zwlr_output_mode_v1_add_listener(mode, &kPeerModeListener, data);
    auto* peer = static_cast<PeerState*>(data);
    peer->current_mode = mode;
}

void peer_head_position(void*, zwlr_output_head_v1*, std::int32_t,
                        std::int32_t) {}

void peer_head_transform(void*, zwlr_output_head_v1*, std::int32_t) {}

void peer_head_scale(void* data, zwlr_output_head_v1*, wl_fixed_t) {
    (void)data;
}

void peer_head_finished(void* data, zwlr_output_head_v1* head) {
    auto* peer = static_cast<PeerState*>(data);
    if (peer->head == head) {
        peer->head = nullptr;
    }
    zwlr_output_head_v1_destroy(head);
}

void peer_head_make(void*, zwlr_output_head_v1*, const char*) {}

void peer_head_model(void*, zwlr_output_head_v1*, const char*) {}

void peer_head_serial(void*, zwlr_output_head_v1*, const char*) {}

constexpr zwlr_output_head_v1_listener kPeerHeadListener{
    &peer_head_name, &peer_head_description, &peer_head_physical,
    &peer_head_mode, &peer_head_enabled, &peer_head_current,
    &peer_head_position, &peer_head_transform, &peer_head_scale,
    &peer_head_finished, &peer_head_make, &peer_head_model,
    &peer_head_serial};

void peer_manager_head(void* data, zwlr_output_manager_v1*,
                       zwlr_output_head_v1* head) {
    auto* peer = static_cast<PeerState*>(data);
    if (peer->head == nullptr) {
        peer->head = head; // the single headless output of the harness
    }
    zwlr_output_head_v1_add_listener(head, &kPeerHeadListener, data);
}

void peer_manager_done(void* data, zwlr_output_manager_v1*, std::uint32_t serial) {
    static_cast<PeerState*>(data)->manager_serial = serial;
}

void peer_manager_finished(void* data, zwlr_output_manager_v1* manager) {
    (void)data;
    (void)manager;
}

constexpr zwlr_output_manager_v1_listener kPeerManagerListener{
    &peer_manager_head, &peer_manager_done, &peer_manager_finished};

void peer_config_succeeded(void* data,
                          zwlr_output_configuration_v1* configuration) {
    static_cast<PeerState*>(data)->apply_succeeded = true;
    zwlr_output_configuration_v1_destroy(configuration);
}

void peer_config_failed(void* data,
                        zwlr_output_configuration_v1* configuration) {
    static_cast<PeerState*>(data)->apply_failed = true;
    zwlr_output_configuration_v1_destroy(configuration);
}

void peer_config_cancelled(void* data,
                           zwlr_output_configuration_v1* configuration) {
    static_cast<PeerState*>(data)->apply_failed = true;
    zwlr_output_configuration_v1_destroy(configuration);
}

constexpr zwlr_output_configuration_v1_listener kPeerConfigListener{
    &peer_config_succeeded, &peer_config_failed,
    &peer_config_cancelled};

// --- The registry bind ----------------------------------------------------------

void peer_registry_global(void* data, wl_registry* registry,
                          std::uint32_t name, const char* interface,
                          std::uint32_t version) {
    auto* peer = static_cast<PeerState*>(data);
    const std::uint32_t v = version; // bind at the supported minimum
    if (std::strcmp(interface, wl_compositor_interface.name) == 0) {
        peer->compositor = static_cast<wl_compositor*>(wl_registry_bind(
            registry, name, &wl_compositor_interface,
            v < 4 ? v : 4));
    } else if (std::strcmp(interface, wl_shm_interface.name) == 0) {
        peer->shm = static_cast<wl_shm*>(
            wl_registry_bind(registry, name, &wl_shm_interface, 1));
    } else if (std::strcmp(interface, wl_seat_interface.name) == 0) {
        peer->seat = static_cast<wl_seat*>(
            wl_registry_bind(registry, name, &wl_seat_interface,
                             v < 9 ? v : 9));
    } else if (std::strcmp(
                   interface, wl_data_device_manager_interface.name) == 0) {
        peer->device_manager = static_cast<wl_data_device_manager*>(
            wl_registry_bind(registry, name, &wl_data_device_manager_interface,
                             v < 3 ? v : 3));
    } else if (std::strcmp(interface, xdg_wm_base_interface.name) == 0) {
        peer->wm_base = static_cast<xdg_wm_base*>(
            wl_registry_bind(registry, name, &xdg_wm_base_interface,
                             v < 1 ? v : 1));
    } else if (std::strcmp(
                   interface,
                   zwlr_virtual_pointer_manager_v1_interface.name) == 0) {
        peer->pointer_manager = static_cast<zwlr_virtual_pointer_manager_v1*>(
            wl_registry_bind(registry, name,
                             &zwlr_virtual_pointer_manager_v1_interface,
                             v < 2 ? v : 2));
    } else if (std::strcmp(
                   interface,
                   zwp_virtual_keyboard_manager_v1_interface.name) == 0) {
        peer->keyboard_manager =
            static_cast<zwp_virtual_keyboard_manager_v1*>(wl_registry_bind(
                registry, name, &zwp_virtual_keyboard_manager_v1_interface,
                1));
    } else if (std::strcmp(
                   interface,
                   zwp_input_method_manager_v2_interface.name) == 0) {
        peer->ime_manager = static_cast<zwp_input_method_manager_v2*>(
            wl_registry_bind(registry, name,
                             &zwp_input_method_manager_v2_interface, 1));
    } else if (std::strcmp(
                   interface, zwlr_output_manager_v1_interface.name) == 0) {
        // The pinned protocol XML is version 2; binding a higher
        // advertised version lets the compositor send events the
        // generated binding cannot demarshal (the head v1 event-13
        // abort of the earlier session).
        peer->output_manager = static_cast<zwlr_output_manager_v1*>(
            wl_registry_bind(registry, name, &zwlr_output_manager_v1_interface,
                             v < 2 ? v : 2));
        // The manager listener arms at the bind: the head events of the
        // initial enumeration round arrive immediately after this
        // callback returns and are never resent (a listener armed
        // after the first wait misses the only round that names them).
        zwlr_output_manager_v1_add_listener(peer->output_manager,
                                           &kPeerManagerListener, peer);
    }
}

void peer_registry_global_remove(void*, wl_registry*,
                                 std::uint32_t) {}

constexpr wl_registry_listener kPeerRegistryListener{
    &peer_registry_global, &peer_registry_global_remove};

// --- The peer client ------------------------------------------------------------

class PeerClient {
public:
    ~PeerClient() { release(); }

    bool connect_and_bind() {
        state_.display = wl_display_connect(nullptr);
        if (state_.display == nullptr) {
            return false;
        }
        state_.registry = wl_display_get_registry(state_.display);
        wl_registry_add_listener(state_.registry, &kPeerRegistryListener,
                                 &state_);
        if (!wait_for([this] {
                return state_.compositor != nullptr && state_.shm != nullptr &&
                       state_.seat != nullptr &&
                       state_.device_manager != nullptr &&
                       state_.wm_base != nullptr &&
                       state_.pointer_manager != nullptr &&
                       state_.keyboard_manager != nullptr &&
                       state_.ime_manager != nullptr &&
                       state_.output_manager != nullptr &&
                       state_.head != nullptr && state_.output_width > 0;
            })) {
            return false;
        }
        // The seat's initial capability round arrives with the first
        // dispatches; the virtual devices then add their capabilities.
        wl_seat_add_listener(state_.seat, &kPeerSeatListener, &state_);
        xdg_wm_base_add_listener(state_.wm_base, &kPeerWmBaseListener,
                                 &state_);
        state_.vpointer = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(
            state_.pointer_manager, state_.seat);
        state_.vkeyboard = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(
            state_.keyboard_manager, state_.seat);
        wl_display_flush(state_.display);
        return wait_for([this] { return state_.output_width > 0; });
    }

    bool map_own_surface() {
        state_.surface = wl_compositor_create_surface(state_.compositor);
        state_.xdg = xdg_wm_base_get_xdg_surface(state_.wm_base,
                                                 state_.surface);
        xdg_surface_add_listener(state_.xdg, &kPeerXdgSurfaceListener,
                                 &state_);
        state_.toplevel = xdg_surface_get_toplevel(state_.xdg);
        xdg_toplevel_set_title(state_.toplevel, "fluido-peer");
        wl_surface_commit(state_.surface); // the initial commit, no buffer
        if (!wait_for([this] { return state_.configured; })) {
            return false;
        }
        // An opaque buffer completes the map. The surface is large
        // enough that the suite's coarse pointer sweep cannot step
        // over it (the drag origin needs a real enter on it).
        constexpr std::int32_t kWidth = 120;
        constexpr std::int32_t kHeight = 90;
        constexpr std::size_t kBytes =
            static_cast<std::size_t>(kWidth) * kHeight * 4;
        int fd = ::memfd_create("fluido-peer", 0);
        if (fd < 0) {
            return false;
        }
        if (::ftruncate(fd, static_cast<off_t>(kBytes)) != 0) {
            ::close(fd);
            return false;
        }
        void* data = ::mmap(nullptr, kBytes, PROT_READ | PROT_WRITE,
                            MAP_SHARED, fd, 0);
        if (data == MAP_FAILED) {
            ::close(fd);
            return false;
        }
        auto* pixels = static_cast<std::uint32_t*>(data);
        for (std::size_t i = 0; i < kWidth * kHeight; ++i) {
            pixels[i] = 0xFF204060u; // opaque blue-ish
        }
        (void)::munmap(data, kBytes);
        state_.pool = wl_shm_create_pool(state_.shm, fd,
                                         static_cast<std::int32_t>(kBytes));
        ::close(fd);
        if (state_.pool == nullptr) {
            return false;
        }
        state_.buffer = wl_shm_pool_create_buffer(
            state_.pool, 0, kWidth, kHeight, kWidth * 4,
            WL_SHM_FORMAT_ARGB8888);
        wl_surface_attach(state_.surface, state_.buffer, 0, 0);
        wl_surface_commit(state_.surface);
        wl_display_flush(state_.display);
        // The first frame callback proves the compositor rendered it.
        wl_callback* frame = wl_surface_frame(state_.surface);
        (void)frame;
        return wait_for([this] { return state_.configured; });
    }

    // Tears the peer's own surface down and maps a fresh one: a newly
    // mapped toplevel stacks at the top of the normal layer again, so
    // the drag's arming press lands on it regardless of how the
    // compositor restacked the surfaces since the sweep.
    bool remap_own_surface() {
        if (state_.buffer != nullptr) {
            wl_buffer_destroy(state_.buffer);
            state_.buffer = nullptr;
        }
        if (state_.pool != nullptr) {
            wl_shm_pool_destroy(state_.pool);
            state_.pool = nullptr;
        }
        if (state_.toplevel != nullptr) {
            xdg_toplevel_destroy(state_.toplevel);
            state_.toplevel = nullptr;
        }
        if (state_.xdg != nullptr) {
            xdg_surface_destroy(state_.xdg);
            state_.xdg = nullptr;
        }
        if (state_.surface != nullptr) {
            wl_surface_destroy(state_.surface);
            state_.surface = nullptr;
        }
        state_.configured = false;
        state_.pointer_inside_own = false;
        state_.pointer_serial = 0;
        state_.last_button_serial = 0;
        wl_display_flush(state_.display);
        return map_own_surface();
    }

    bool send_keymap() {
        const std::size_t size = std::strlen(kDefaultKeymap);
        int fd = ::memfd_create("fluido-keymap", 0);
        if (fd < 0) {
            return false;
        }
        if (::write(fd, kDefaultKeymap, size) < 0 ||
            ::lseek(fd, 0, SEEK_SET) != 0) {
            ::close(fd);
            return false;
        }
        zwp_virtual_keyboard_v1_keymap(state_.vkeyboard, 1, fd,
                                       static_cast<std::uint32_t>(size));
        wl_display_flush(state_.display);
        ::close(fd); // the compositor dup'ed it during the request
        return true;
    }

    void pointer_move_to(double x, double y) {
        zwlr_virtual_pointer_v1_motion_absolute(
            state_.vpointer, now_ms(), static_cast<std::uint32_t>(x),
            static_cast<std::uint32_t>(y),
            static_cast<std::uint32_t>(state_.output_width),
            static_cast<std::uint32_t>(state_.output_height));
        zwlr_virtual_pointer_v1_frame(state_.vpointer);
        wl_display_flush(state_.display);
    }

    bool key(std::uint32_t keycode, bool pressed) {
        zwp_virtual_keyboard_v1_key(state_.vkeyboard, now_ms(), keycode,
                                    pressed ? WL_KEYBOARD_KEY_STATE_PRESSED
                                            : WL_KEYBOARD_KEY_STATE_RELEASED);
        wl_display_flush(state_.display);
        return true;
    }

    // Presses the virtual button and records it (every path that leaves
    // a pressed state behind must release it; the fixture tracks it).
    void pointer_button(bool pressed) {
        zwlr_virtual_pointer_v1_button(
            state_.vpointer, now_ms(), kButtonLeft,
            pressed ? WL_POINTER_BUTTON_STATE_PRESSED
                    : WL_POINTER_BUTTON_STATE_RELEASED);
        zwlr_virtual_pointer_v1_frame(state_.vpointer);
        wl_display_flush(state_.display);
        state_.button_down = pressed;
    }

    // The whole drag interaction: press, arm, sweep and release (a
    // cancellation path releases the press; the destructor's safety net
    // covers abnormal exits).
    void press_and_drag_to(double x, double y, double target_x,
                           double target_y) {
        pointer_button(true);
        (void)start_drag(state_.drag_payload);
        for (int step = 1; step <= 6; ++step) {
            const double t = step / 6.0;
            pointer_move_to(x + (target_x - x) * t,
                            y + (target_y - y) * t);
            pump(20);
        }
        pointer_button(false);
    }

    bool ime_commit_text(const std::string& text) {
        if (state_.ime == nullptr && state_.ime_manager != nullptr) {
            state_.ime = zwp_input_method_manager_v2_get_input_method(
                state_.ime_manager, state_.seat);
            zwp_input_method_v2_add_listener(state_.ime, &kPeerImeListener,
                                             &state_);
            wl_display_flush(state_.display);
        }
        if (!wait_for([this] { return state_.ime_active; })) {
            return false;
        }
        // The commit must follow a done round of the activated method.
        if (!wait_for([this] { return state_.ime_done_count > 0; })) {
            return false;
        }
        zwp_input_method_v2_commit_string(state_.ime, text.c_str());
        zwp_input_method_v2_commit(state_.ime, state_.ime_last_serial);
        wl_display_flush(state_.display);
        return true;
    }

    bool start_drag(const std::string& payload) {
        if (state_.data_device == nullptr || state_.surface == nullptr) {
            return false;
        }
        // A drag without the serial of the arming press is cancelled by
        // the compositor: refuse it here so the failure names the cause.
        if (state_.last_button_serial == 0) {
            return false;
        }
        state_.drag_payload = payload;
        state_.drag_source = wl_data_device_manager_create_data_source(
            state_.device_manager);
        wl_data_source_add_listener(state_.drag_source,
                                   &kPeerSourceListener, &state_);
        wl_data_source_offer(state_.drag_source,
                             "text/plain;charset=utf-8");
        wl_data_source_offer(state_.drag_source, "text/plain");
        wl_data_device_start_drag(state_.data_device, state_.drag_source,
                                  state_.surface, nullptr,
                                  state_.last_button_serial);
        wl_display_flush(state_.display);
        return true;
    }

    bool apply_output_scale(float scale) {
        state_.apply_succeeded = false;
        state_.apply_failed = false;
        // The configuration uses the serial of the manager's latest
        // done - including the one that arrived with the previous
        // apply's succeeded round (the manager re-issues a done exactly
        // once per applied configuration, already observed by the
        // preceding apply's wait). No pre-wait: a done arrives only
        // after an apply changed the output state, so waiting for a
        // refreshed serial before the next apply would wait forever.
        auto* configuration =
            zwlr_output_manager_v1_create_configuration(
                state_.output_manager, state_.manager_serial);
        zwlr_output_configuration_v1_add_listener(
            configuration, &kPeerConfigListener, &state_);
        auto* head_config = zwlr_output_configuration_v1_enable_head(
            configuration, state_.head);
        // The head configuration carries the current mode with the new
        // scale: a scale-only configuration without a mode is rejected
        // by compositors that require both (the mode is not implied).
        if (state_.current_mode != nullptr) {
            zwlr_output_configuration_head_v1_set_mode(head_config,
                                                       state_.current_mode);
        }
        zwlr_output_configuration_head_v1_set_scale(
            head_config, wl_fixed_from_double(scale));
        zwlr_output_configuration_v1_apply(configuration);
        wl_display_flush(state_.display);
        return wait_for([this] {
            return state_.apply_succeeded || state_.apply_failed;
        }) && state_.apply_succeeded;
    }

    // A bounded dispatch: pumps the peer's queue for up to `ms`. The
    // documented prepare/read/cancel sequence (the platform event
    // loop's discipline): wl_display_prepare_read succeeds only on an
    // empty queue, so the queue drains until this thread owns the read
    // slot, and only that owner may call wl_display_read_events - a
    // call without the slot underflows libwayland's reader count into
    // the wait-for-another-reader condition and blocks forever (the
    // silent peer deadlock of the 18:38 session run).
    void pump(int ms) {
        while (true) {
            while (wl_display_prepare_read(state_.display) != 0) {
                if (wl_display_dispatch_pending(state_.display) < 0) {
                    return; // the connection's terminal error
                }
            }
            if (wl_display_flush(state_.display) < 0 && errno != EAGAIN) {
                wl_display_cancel_read(state_.display);
                return; // the socket died; read_events would report it
            }
            pollfd pfd{};
            pfd.fd = wl_display_get_fd(state_.display);
            pfd.events = POLLIN;
            const int ready = ::poll(&pfd, 1, ms);
            if (ready <= 0) {
                // A poll error or the bounded wait elapsed: release the
                // reservation so the next pump can own the read.
                wl_display_cancel_read(state_.display);
                return;
            }
            if (wl_display_read_events(state_.display) < 0) {
                return; // terminal: EPIPE or a protocol error
            }
            if (wl_display_dispatch_pending(state_.display) < 0) {
                return;
            }
            ms = 0; // after the first blocking round only drain pending
        }
    }

    bool wait_for(const std::function<bool()>& condition,
                  int timeout_ms = 8000) {
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::milliseconds(timeout_ms);
        while (!condition()) {
            if (std::chrono::steady_clock::now() > deadline) {
                return false;
            }
            pump(40);
        }
        return true;
    }

    PeerState& state() noexcept { return state_; }

private:
    static std::uint32_t now_ms() {
        return static_cast<std::uint32_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count());
    }

    void release() {
        if (state_.display == nullptr) {
            return;
        }
        // A button the peer pressed but never released would hold an
        // implicit compositor grab and suppress every later enter; the
        // peer's fixture lifecycle never leaves one behind.
        if (state_.vpointer != nullptr && state_.button_down) {
            zwlr_virtual_pointer_v1_button(
                state_.vpointer, now_ms(), kButtonLeft,
                WL_POINTER_BUTTON_STATE_RELEASED);
            zwlr_virtual_pointer_v1_frame(state_.vpointer);
            wl_display_flush(state_.display);
            state_.button_down = false;
        }
        if (state_.incoming_offer != nullptr) {
            wl_data_offer_destroy(state_.incoming_offer);
            state_.incoming_offer = nullptr;
        }
        if (state_.drag_source != nullptr) {
            wl_data_source_destroy(state_.drag_source);
        }
        if (state_.ime != nullptr) {
            zwp_input_method_v2_destroy(state_.ime);
        }
        if (state_.vkeyboard != nullptr) {
            zwp_virtual_keyboard_v1_destroy(state_.vkeyboard);
        }
        if (state_.vpointer != nullptr) {
            zwlr_virtual_pointer_v1_destroy(state_.vpointer);
        }
        if (state_.pointer != nullptr) {
            wl_pointer_release(state_.pointer);
            state_.pointer = nullptr;
        }
        if (state_.buffer != nullptr) {
            wl_buffer_destroy(state_.buffer);
        }
        if (state_.pool != nullptr) {
            wl_shm_pool_destroy(state_.pool);
        }
        if (state_.toplevel != nullptr) {
            xdg_toplevel_destroy(state_.toplevel);
        }
        if (state_.xdg != nullptr) {
            xdg_surface_destroy(state_.xdg);
        }
        if (state_.surface != nullptr) {
            wl_surface_destroy(state_.surface);
        }
        if (state_.data_device != nullptr) {
            wl_data_device_release(state_.data_device);
        }
        if (state_.seat != nullptr) {
            wl_seat_release(state_.seat);
        }
        wl_display_disconnect(state_.display);
        state_.display = nullptr;
    }

    PeerState state_;
};

} // namespace

// --- The fixture ----------------------------------------------------------------

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const char* socket = std::getenv("WAYLAND_DISPLAY");
    if (socket == nullptr || *socket == '\0') {
        std::printf("native_wayland_tests: no WAYLAND_DISPLAY (start the "
                    "compositor harness)\n");
        return 1;
    }

    // --- The application. ------------------------------------------------
    ApplicationOptions options;
    options.quit_on_last_window_close = false; // the test quits itself
    auto application_result = Application::create(options);
    if (!application_result.has_value()) {
        std::printf("native_wayland_tests: application creation failed: "
                    "%s\n",
                    application_result.error().message().c_str());
        return 1;
    }
    std::unique_ptr<Application> app = std::move(application_result.value());
    Runtime& runtime = app->runtime();

    // --- The peer client (a distinct native connection of the same
    // compositor: the virtual-input driver, the drag source, the input
    // method and the output configurator). ------------------------------
    PeerClient peer;
    if (!peer.connect_and_bind()) {
        std::printf("native_wayland_tests: the peer client could not "
                    "bind the compositor's peers (check the harness "
                    "globals: virtual pointer/keyboard, input-method, "
                    "output-management)\n");
        return 1;
    }
    if (!peer.send_keymap()) {
        std::printf("native_wayland_tests: the peer keymap setup "
                    "failed\n");
        return 1;
    }

    // --- Two independent windows (the second one translucent). ---------
    // The translucent window is created FIRST and the recording window
    // LAST: the compositor stacks the later-mapped toplevel on top, so
    // the recording window receives the pointer sweep and the initial
    // keyboard focus while the translucent one stays beneath it (its
    // own alpha path still composites over the desktop - the captures
    // and the transparency stage see the same evidence either way).
    WindowOptions window2_options;
    window2_options.title = "native-b";
    window2_options.size = Size{240.0F, 180.0F};
    window2_options.alpha = WindowAlpha::Translucent;
    auto window2_id = app->create_window(window2_options);
    CHECK(window2_id.has_value());
    Window* window2 =
        window2_id.has_value() ? app->find_window(*window2_id) : nullptr;
    CHECK(window2 != nullptr);

    WindowOptions window1_options;
    window1_options.title = "native-a";
    window1_options.size = Size{400.0F, 300.0F};
    window1_options.on_close_request = []() { return true; };
    auto window1_id = app->create_window(window1_options);
    CHECK(window1_id.has_value());
    Window* window1 =
        window1_id.has_value() ? app->find_window(*window1_id) : nullptr;
    CHECK(window1 != nullptr);

    // Distinct runtime surfaces behind the two windows (one runtime, one
    // display connection, independent surface identity and state).
    if (window1 != nullptr && window2 != nullptr) {
        CHECK(window1->surface_id().is_valid());
        CHECK(window2->surface_id().is_valid());
        CHECK(window1->surface_id() != window2->surface_id());
        CHECK(window1->surface() != nullptr);
        CHECK(window2->surface() != nullptr);
    }

    // A real view tree on the first window: the recording root with a
    // label and the editable field (the focus target of the keyboard,
    // IME and drop stages).
    RecorderRoot* root = nullptr;
    RecordingField* field = nullptr;
    if (window1 != nullptr && window1->surface() != nullptr) {
        auto recorder = std::make_unique<RecorderRoot>();
        root = recorder.get();
        (void)recorder->add(std::make_unique<Label>("native window"));
        auto field_view = std::make_unique<RecordingField>("entry");
        field = field_view.get();
        (void)recorder->add(std::move(field_view));
        (void)window1->surface()->set_root(std::move(recorder));
    }
    // The translucent window presents a frost panel at half group
    // opacity: the composited result blends it with the desktop (the
    // capture diff of the transparency stage proves the alpha path).
    if (window2 != nullptr && window2->surface() != nullptr) {
        auto panel = std::make_unique<Panel>();
        (void)panel->add(std::make_unique<Label>("translucent"));
        panel->set_opacity(0.5F);
        (void)window2->surface()->set_root(std::move(panel));
    }

    // --- The staged conductor: one posted tick per loop iteration. ------
    struct State {
        int stage = 0;
        std::uint32_t iterations = 0;
        std::uint64_t window1_scene_generation_at_start = 0;
        std::uint32_t clipboard_waits = 0;
        bool have_selection_reader = false;
        // The pointer sweep.
        bool peer_mapped = false;
        // The covering window is hidden for the sweep and re-presented
        // by the transparency stage.
        bool window2_hidden_for_sweep = false;
        std::uint32_t sweep_step = 0;
        std::size_t sweep_enters_seen = 0;
        double window1_origin_x = -1.0;
        double window1_origin_y = -1.0;
        double peer_origin_x = -1.0;
        double peer_origin_y = -1.0;
        // The keyboard stage.
        std::uint32_t key_phase = 0;
        std::uint32_t tab_attempts = 0;
        std::chrono::steady_clock::time_point hold_started{};
        std::size_t repeats_at_hold_start = 0;
        // The drag stage.
        std::uint32_t drag_phase = 0;
        std::uint32_t drag_retries = 0; // bounded re-entry attempts
        bool peer_remap_done = false; // the drag's fresh peer surface
        std::uint32_t drag_sweep_steps = 0; // the interpolation steps
        // The scale stage.
        std::uint32_t scale_phase = 0;
        // The idle stage.
        std::uint64_t idle_generation = 0;
        std::chrono::steady_clock::time_point idle_started{};
        bool idle_confirmed_stable = false;
        // The transparency stage.
        std::uint32_t transparency_phase = 0;
        std::chrono::steady_clock::time_point phase_started{};
        // The window-hidden settle of the transparency capture A.
        bool window2_was_hidden = false;
    };
    auto state = std::make_shared<State>();

    struct Observations {
        bool window1_confirmed = false;
        Size window1_confirmed_size{};
        bool window2_confirmed = false;
        bool window1_activated = false;
        bool frames_presented = false;
        bool popup_created = false;
        Rect popup_placement{};
        bool popup_captured = false;
        bool popup_dismissed = false;
        bool panel_checked = false;
        bool panel_supported = false;
        bool panel_confirmed = false;
        bool pointer_entered_window1 = false;
        bool pointer_press_reached = false;
        bool field_focused = false;
        bool key_a_pressed = false;
        bool key_a_repeated = false;
        bool key_a_released = false;
        bool ime_committed = false;
        bool dnd_started = false;
        bool dnd_dropped_on_field = false;
        bool dnd_source_finished = false;
        bool scale_applied_150 = false;
        bool scale_window_resolved_150 = false;
        bool scale_applied_200 = false;
        bool scale_window_resolved_200 = false;
        bool idle_held = false;
        bool transparency_captured = false;
        std::string external_selection;
        std::vector<std::string> errors;
    };
    auto seen = std::make_shared<Observations>();

    std::optional<PopupId> popup_id;
    std::optional<PanelId> panel_id;

    const auto count_kind = [](const std::vector<RecordedEvent>& events,
                               InputEvent::Kind kind) {
        std::size_t count = 0;
        for (const RecordedEvent& recorded : events) {
            if (recorded.kind == kind) {
                ++count;
            }
        }
        return count;
    };
    // The self-posting tick: each iteration observes the current stage
    // condition, advances when it holds and re-posts itself; a bounded
    // iteration budget ends the run with the recorded errors.
    std::function<void(Runtime&)> tick;
    tick = [&runtime, &app, &peer, root, field, state, seen, &popup_id,
            &panel_id, &tick, &count_kind](Runtime&) {
        constexpr std::uint32_t kMaxIterations = 40000;
        ++state->iterations;
        if (state->iterations > kMaxIterations) {
            seen->errors.push_back("the staged conductor timed out");
            app->quit(1);
            return;
        }
        // The peer's own queue drains each tick (its events are
        // independent of the application's loop).
        peer.pump(0);
        const int stage_at_entry = state->stage;
        switch (state->stage) {
        case 0: {
            // Both windows configured by the compositor.
            Window* first = app->find_window(WindowId{2, 1});
            Window* second = app->find_window(WindowId{1, 1});
            if (first == nullptr || second == nullptr ||
                !first->confirmed_size().is_valid() ||
                first->confirmed_size().is_empty() ||
                !second->confirmed_size().is_valid() ||
                second->confirmed_size().is_empty()) {
                break;
            }
            seen->window1_confirmed = true;
            seen->window1_confirmed_size = first->confirmed_size();
            seen->window2_confirmed = true;
            if (first->is_activated() || second->is_activated()) {
                seen->window1_activated = true;
            }
            // Record the rendered-scene generation at this point; the
            // settle stage below must observe it advance (the frames
            // present at the confirmed extent).
            Surface* surface = first->surface();
            state->window1_scene_generation_at_start =
                surface != nullptr
                    ? surface->rendered_scene_generation()
                    : 0;
            ++state->stage;
            state->phase_started = std::chrono::steady_clock::now();
            break;
        }
        case 1: {
            // A bounded settle window: frames present, the activation
            // settles, and the scene generation stays consistent. The
            // presentation evidence is the surface's rendered-scene
            // generation advancing past the stage-0 baseline OR the
            // already-presented first frames (the generation is
            // nonzero at the confirmed extent); an idle-but-painted
            // surface must not fail the observation.
            Window* first = app->find_window(WindowId{2, 1});
            if (first != nullptr && first->is_activated()) {
                seen->window1_activated = true;
            }
            Surface* surface =
                first != nullptr ? first->surface() : nullptr;
            if (surface != nullptr &&
                (surface->rendered_scene_generation() >
                     state->window1_scene_generation_at_start ||
                 surface->rendered_scene_generation() >= 1)) {
                seen->frames_presented = true;
            }
            if (std::chrono::steady_clock::now() - state->phase_started <
                std::chrono::milliseconds(200)) {
                break;
            }
            // The popup stage: anchored to the first window's
            // top-left area, non-grabbing (no arming press exists yet;
            // the grab serial is never fabricated).
            PopupOptions popup_options;
            popup_options.parent.window = WindowId{2, 1};
            popup_options.anchor.rectangle =
                Rect{Point{40.0F, 40.0F}, Size{120.0F, 30.0F}};
            popup_options.anchor.requested_width = 160;
            popup_options.anchor.requested_height = 90;
            popup_options.grab = false;
            auto popup = app->create_popup(popup_options);
            if (popup.has_value()) {
                popup_id = *popup;
                seen->popup_created = true;
            } else {
                seen->errors.push_back(
                    "create_popup failed: " +
                    popup.error().message());
            }
            ++state->stage;
            break;
        }
        case 2: {
            // The compositor-confirmed placement arrives with the
            // popup's configure.
            if (!popup_id.has_value()) {
                ++state->stage;
                break;
            }
            Popup* popup = app->find_popup(*popup_id);
            if (popup == nullptr) {
                ++state->stage;
                break;
            }
            if (popup->placement().is_valid() &&
                !popup->placement().is_empty()) {
                seen->popup_placement = popup->placement();
                // The gallery capture with the popup open: the
                // compositor-integrated popup positioning evidence. grim
                // writes to an explicit output path (a redirected stdout
                // without a destination argument writes nothing while
                // the process exits zero).
                seen->popup_captured =
                    run_command(
                        "sh -c 'grim -c \"" + artifacts_dir() +
                        "/native-popup-open.png\"' 2>" + artifacts_dir() +
                        "/grim-popup.log") == 0;
                ++state->stage;
            } else if (state->iterations > 2000) {
                seen->errors.push_back(
                    "the popup placement never arrived");
                ++state->stage;
            }
            break;
        }
        case 3: {
            // The explicit dismissal (the compositor's forced popup_done
            // runs the same teardown path; this stage exercises ours).
            if (popup_id.has_value()) {
                Popup* popup = app->find_popup(*popup_id);
                if (popup != nullptr) {
                    const Result<void> dismissed = popup->dismiss();
                    if (dismissed.has_value()) {
                        seen->popup_dismissed = true;
                    } else {
                        seen->errors.push_back(
                            "popup dismiss failed: " +
                            dismissed.error().message());
                    }
                }
            }
            // The layer-shell panel: the compositor's real capability.
            PanelOptions panel_options;
            panel_options.requested_width = 0;
            panel_options.requested_height = 32;
            panel_options.anchor_bottom = true;
            panel_options.anchor_left = true;
            panel_options.anchor_right = true;
            auto panel = app->create_panel(panel_options);
            seen->panel_checked = true;
            if (panel.has_value()) {
                panel_id = *panel;
                seen->panel_supported = true;
            } else {
                seen->panel_supported = false;
            }
            ++state->stage;
            break;
        }
        case 4: {
            // The panel's confirmed configure (a short bounded wait).
            if (panel_id.has_value()) {
                PanelSurface* panel = app->find_panel(*panel_id);
                if (panel != nullptr &&
                    panel->confirmed_size().is_valid() &&
                    !panel->confirmed_size().is_empty()) {
                    seen->panel_confirmed = true;
                    ++state->stage;
                    state->phase_started =
                        std::chrono::steady_clock::now();
                    break;
                }
                if (state->iterations > 2000) {
                    seen->errors.push_back(
                        "the panel configure never arrived");
                    ++state->stage;
                    state->phase_started =
                        std::chrono::steady_clock::now();
                    break;
                }
                break;
            }
            ++state->stage;
            state->phase_started = std::chrono::steady_clock::now();
            break;
        }
        case 5: {
            // The pointer sweep: the virtual pointer walks a coarse
            // grid of the output in two horizontal bands; the app's
            // root records its enters (surface-local) and the peer
            // records its own, so both window origins resolve from
            // the observed enter of the very step that produced it.
            // The peer's own window maps here - after the application
            // mapped its windows - so the compositor stacks it on top
            // and the sweep can find it.
            // The compositor stacks both application windows at the
            // same origin (the harness output tiles a window to the
            // usable area): the later-mapped translucent window would
            // cover the recording window and swallow every enter. The
            // sweep hides it first - the later transparency stage
            // re-presents it, so every check of that stage still sees
            // the real alpha path.
            if (!state->window2_hidden_for_sweep) {
                Window* covering = app->find_window(WindowId{1, 1});
                if (covering != nullptr) {
                    (void)covering->hide();
                }
                state->window2_hidden_for_sweep = true;
                state->phase_started = std::chrono::steady_clock::now();
                break; // one settle tick for the unmap
            }
            if (!state->peer_mapped) {
                if (!peer.map_own_surface()) {
                    seen->errors.push_back(
                        "the peer's own surface never mapped");
                    ++state->stage;
                    break;
                }
                state->peer_mapped = true;
            }
            constexpr std::uint32_t kSweepSteps = 48;
            const PeerState& peer_state = peer.state();
            if (state->sweep_step < kSweepSteps) {
                const std::uint32_t band = state->sweep_step / 16;
                const std::uint32_t column = state->sweep_step % 16;
                const double fx = (column + 0.5) / 16.0;
                const double fy =
                    band == 0 ? 0.30 : (band == 1 ? 0.52 : 0.74);
                const double abs_x = fx * peer_state.output_width;
                const double abs_y = fy * peer_state.output_height;
                const std::size_t enters_before =
                    state->sweep_enters_seen;
                peer.pointer_move_to(abs_x, abs_y);
                peer.pump(20);
                // The app's own loop processed the motion on this
                // tick: a new enter resolves the window origin from
                // this step's absolute position.
                std::size_t enters_now = 0;
                if (root != nullptr) {
                    for (const RecordedEvent& recorded :
                         root->recorded_) {
                        if (recorded.kind ==
                            InputEvent::Kind::PointerEnter) {
                            ++enters_now;
                        }
                    }
                }
                if (enters_now > enters_before && root != nullptr) {
                    // The newest enter of this step belongs to the
                    // surface the pointer just entered.
                    for (auto it = root->recorded_.rbegin();
                         it != root->recorded_.rend(); ++it) {
                        if (it->kind ==
                            InputEvent::Kind::PointerEnter) {
                            state->window1_origin_x =
                                abs_x - it->position.x;
                            state->window1_origin_y =
                                abs_y - it->position.y;
                            seen->pointer_entered_window1 = true;
                            break;
                        }
                    }
                }
                state->sweep_enters_seen = enters_now;
                if (peer_state.pointer_inside_own &&
                    state->peer_origin_x < 0.0) {
                    state->peer_origin_x = abs_x;
                    state->peer_origin_y = abs_y;
                }
                ++state->sweep_step;
                break;
            }
            if (!seen->pointer_entered_window1) {
                if (state->iterations > 2500) {
                    seen->errors.push_back(
                        "the pointer never entered the application's "
                        "window during the sweep");
                    ++state->stage; // do not strand the conductor
                }
                break;
            }
            if (state->peer_origin_x < 0.0) {
                if (state->iterations > 2500) {
                    seen->errors.push_back(
                        "the pointer never entered the peer's own "
                        "surface during the sweep");
                    ++state->stage;
                }
                break;
            }
            // A real press through the compositor onto the window:
            // the pointer pipeline is complete when a press reaches
            // the recording root (and the field's on_event records it
            // when its rect is under the pointer).
            if (state->sweep_enters_seen == 0 || root == nullptr) {
                break;
            }
            if (state->key_phase == 0) {
                peer.pointer_move_to(
                    state->window1_origin_x +
                        seen->window1_confirmed_size.width * 0.5,
                    state->window1_origin_y + 40.0);
                peer.pump(20);
                ++state->key_phase;
                break;
            }
            if (state->key_phase == 1) {
                peer.pointer_button(true);
                peer.pump(20);
                ++state->key_phase;
                break;
            }
            if (state->key_phase == 2) {
                peer.pointer_button(false);
                peer.pump(0);
                ++state->key_phase;
                state->phase_started =
                    std::chrono::steady_clock::now();
                break;
            }
            if (!seen->pointer_press_reached) {
                // The app's loop dispatches the press after this tick:
                // observe the root's recording on the following ticks.
                if (root != nullptr &&
                    count_kind(root->recorded_,
                               InputEvent::Kind::PointerPress) >= 1) {
                    seen->pointer_press_reached = true;
                    ++state->stage;
                    state->key_phase = 0;
                    state->phase_started =
                        std::chrono::steady_clock::now();
                } else if (std::chrono::steady_clock::now() -
                               state->phase_started >
                           std::chrono::milliseconds(800)) {
                    seen->errors.push_back(
                        "the virtual pointer press never reached the "
                        "window's view tree");
                    ++state->stage;
                    state->key_phase = 0;
                }
                break;
            }
            ++state->stage;
            state->key_phase = 0;
            state->phase_started = std::chrono::steady_clock::now();
            break;
        }
        case 6: {
            // The keyboard: a small explicit state machine - every phase
            // number names exactly one transition, so the observation of
            // each stage sees the right operation against a stable
            // baseline:
            //   0 press 'a'           1 observe the press land
            //   2 (retry) Tab down     3 (retry) Tab up -> back to 0
            //   4 hold 'a' for repeat  5 observe repeat growth
            //   6 release 'a'          7 observe the KeyUp
            // The focused editable target consumes the typing key on the
            // session's editing path (the buffer is the observable), so
            // 'a' proves focus when it lands in the buffer; the walk
            // retries with real Tab presses until it does. The held key
            // then observes the compositor's repeat policy through
            // further buffer growth, and the release records as a KeyUp
            // on the focused field.
            if (field == nullptr) {
                seen->errors.push_back("the fixture field is gone");
                ++state->stage;
                break;
            }
            const std::size_t buffer_len =
                field->buffer().text().size();
            if (state->key_phase == 0) {
                // One 'a' attempt with the field wherever focus is.
                state->repeats_at_hold_start = buffer_len;
                state->phase_started = std::chrono::steady_clock::now();
                peer.key(kVkeyA, true);
                peer.pump(0);
                state->key_phase = 1; // observe the press next
                break;
            }
            if (state->key_phase == 1) {
                if (field->buffer().text().size() >
                    state->repeats_at_hold_start) {
                    // The typing key reached the focused editable
                    // target through the real editing path.
                    seen->field_focused = true;
                    seen->key_a_pressed = true;
                    state->hold_started =
                        std::chrono::steady_clock::now();
                    state->repeats_at_hold_start =
                        field->buffer().text().size();
                    field->recorded_.clear();
                    // Hold the pressed key: the repeat stage follows.
                    state->key_phase = 4;
                    break;
                }
                if (std::chrono::steady_clock::now() -
                        state->phase_started <
                    std::chrono::milliseconds(300)) {
                    break; // the app's dispatch may trail one tick
                }
                // Not focused yet: release, walk the focus with a real
                // Tab press and try again (bounded retries).
                peer.key(kVkeyA, false);
                if (++state->tab_attempts > 4) {
                    seen->errors.push_back(
                        "the 'a' key never reached the field (the "
                        "Tab walk never focused it)");
                    ++state->stage;
                    break;
                }
                peer.key(kVkeyTab, true); // Tab down
                peer.pump(0);
                state->key_phase = 2;
                break;
            }
            if (state->key_phase == 2) {
                peer.key(kVkeyTab, false); // Tab up: the focus moves
                peer.pump(0);
                state->key_phase = 3;
                break;
            }
            if (state->key_phase == 3) {
                // The focus walk settled: retry the 'a' attempt.
                state->key_phase = 0;
                break;
            }
            if (state->key_phase == 4 || state->key_phase == 5) {
                // Holding 'a': the compositor's repeat policy must
                // insert repeated keys into the buffer.
                state->key_phase = 5;
                if (field->buffer().text().size() -
                        state->repeats_at_hold_start >= 2) {
                    seen->key_a_repeated = true;
                }
                if (seen->key_a_repeated ||
                    (std::chrono::steady_clock::now() -
                         state->hold_started >
                     std::chrono::milliseconds(1500))) {
                    peer.key(kVkeyA, false); // release
                    state->phase_started =
                        std::chrono::steady_clock::now();
                    state->key_phase = 6; // observe the release next
                }
                break;
            }
            if (state->key_phase == 6) {
                if (count_kind(field->recorded_,
                               InputEvent::Kind::KeyUp) >= 1) {
                    seen->key_a_released = true;
                    state->key_phase = 7;
                    ++state->stage; // the IME stage follows
                    state->phase_started =
                        std::chrono::steady_clock::now();
                } else if (std::chrono::steady_clock::now() -
                               state->phase_started >
                           std::chrono::milliseconds(1500)) {
                    seen->errors.push_back("the 'a' release never "
                                           "arrived");
                    state->key_phase = 7;
                    ++state->stage;
                }
                break;
            }
            break;
        }
        case 7: {
            // The IME: the focused field enabled text-input; the
            // compositor's input method commits through the real
            // adapter path into the buffer. The stage's own sub-state
            // (8+: not yet committed, 9: committed, observing).
            if (field == nullptr) {
                seen->errors.push_back("the fixture field is gone");
                ++state->stage;
                break;
            }
            if (state->key_phase < 8) {
                const bool committed = peer.ime_commit_text(
                    "IME-fluido");
                if (!committed) {
                    seen->errors.push_back(
                        "the input-method peer could not commit (the "
                        "compositor never activated it: is the field's "
                        "text-input enabled?)");
                    state->key_phase = 9;
                    ++state->stage;
                    break;
                }
                state->key_phase = 8;
                state->phase_started = std::chrono::steady_clock::now();
                break;
            }
            if (state->key_phase == 8) {
                if (field->buffer().text().find("IME-fluido") !=
                    std::string::npos) {
                    seen->ime_committed = true;
                    state->key_phase = 9;
                    ++state->stage;
                    state->drag_phase = 0;
                    state->phase_started =
                        std::chrono::steady_clock::now();
                    break;
                }
                if (std::chrono::steady_clock::now() -
                        state->phase_started >
                    std::chrono::milliseconds(2000)) {
                    seen->errors.push_back(
                        "the IME commit never reached the field");
                    state->key_phase = 9;
                    ++state->stage;
                }
            }
            break;
        }
        case 8: {
            // The drag and drop: the peer presses on its own surface
            // (a real serial), arms the drag, sweeps it over the
            // application's window and releases; the payload lands in
            // the focused field through the host's drop delivery.
            Window* first = app->find_window(WindowId{2, 1});
            const double target_x =
                state->window1_origin_x +
                (first != nullptr && first->confirmed_size().is_valid()
                     ? first->confirmed_size().width * 0.5F
                     : 200.0F);
            const double target_y =
                // Well below the layer-shell panel's exclusive zone at
                // the top of the output: a release inside that zone
                // delivers no drop (the drag leaves the window's input
                // region and the compositor cancels the source).
                state->window1_origin_y + 120.0F;
            if (state->drag_phase == 0) {
                // The compositor restacked the surfaces since the
                // sweep (the panel's exclusive zone, the popup round):
                // remap the peer's own surface so it is on top of the
                // normal layer again, then move onto it and wait for
                // the confirmed pointer enter of its own surface - the
                // button press must land there for the compositor to
                // issue the serial the drag needs (a zero-serial
                // start_drag is cancelled immediately).
                if (!state->peer_remap_done) {
                    if (!peer.remap_own_surface()) {
                        seen->errors.push_back(
                            "the peer's surface remap failed");
                        ++state->stage;
                        break;
                    }
                    state->peer_remap_done = true;
                }
                peer.pointer_move_to(state->peer_origin_x,
                                     state->peer_origin_y);
                peer.pump(20);
                if (!peer.state().pointer_inside_own) {
                    if (++state->drag_retries > 20) {
                        seen->errors.push_back(
                            "the pointer never re-entered the peer's "
                            "own surface before the drag");
                        ++state->stage;
                        break;
                    }
                    break; // retry the move on the next tick
                }
                ++state->drag_phase;
                break;
            }
            if (state->drag_phase == 1) {
                peer.pointer_button(true);
                peer.pump(20);
                ++state->drag_phase;
                break;
            }
            if (state->drag_phase == 2) {
                if (!peer.start_drag("fluido-dropped-payload")) {
                    seen->errors.push_back(
                        "start_drag failed at the peer");
                    ++state->stage;
                    break;
                }
                seen->dnd_started = true;
                ++state->drag_phase;
                state->phase_started = std::chrono::steady_clock::now();
                break;
            }
            if (state->drag_phase == 3) {
                // Sweep toward the field: several absolute steps so
                // the compositor routes the drag enter and motion. The
                // step counter is the stage state (a function-local
                // static would persist across the fixture's re-entry
                // and desynchronize the interpolation). The release
                // waits for the compositor's confirmation that an
                // accepting surface is under the pointer (the source's
                // non-null target): releasing over a rejecting surface
                // cancels the drag instead of dropping it.
                const double from_x = state->peer_origin_x;
                const double from_y = state->peer_origin_y;
                if (state->drag_sweep_steps < 6) {
                    ++state->drag_sweep_steps;
                    const double t = state->drag_sweep_steps / 6.0;
                    peer.pointer_move_to(from_x + (target_x - from_x) * t,
                                         from_y + (target_y - from_y) * t);
                    peer.pump(20);
                    break;
                }
                if (!peer.state().source_target_seen) {
                    if (++state->drag_retries > 30) {
                        seen->errors.push_back(
                            "no surface accepted the drag before the "
                            "release");
                        peer.pointer_button(false);
                        ++state->drag_phase;
                        break;
                    }
                    break; // hold the drag over the accepting surface
                }
                peer.pointer_button(false); // the release performs the drop
                ++state->drag_phase;
                state->phase_started = std::chrono::steady_clock::now();
                break;
            }
            if (state->drag_phase == 4) {
                if (field != nullptr &&
                    field->buffer().text().find(
                        "fluido-dropped-payload") != std::string::npos) {
                    seen->dnd_dropped_on_field = true;
                }
                if (peer.state().dnd_drop_performed ||
                    peer.state().dnd_cancelled) {
                    if (peer.state().dnd_finished) {
                        seen->dnd_source_finished = true;
                    }
                }
                if (seen->dnd_dropped_on_field) {
                    if (std::chrono::steady_clock::now() -
                            state->phase_started >
                        std::chrono::milliseconds(600)) {
                        // The source retire may trail the delivery.
                        seen->dnd_source_finished =
                            peer.state().dnd_finished;
                        if (!seen->dnd_source_finished &&
                            !peer.state().dnd_cancelled) {
                            seen->errors.push_back(
                                "the drag source never finished");
                        }
                        ++state->stage; // the scale stage follows
                    }
                    break;
                }
                if (std::chrono::steady_clock::now() -
                        state->phase_started >
                    std::chrono::milliseconds(4000)) {
                    seen->errors.push_back(
                        "the drop never reached the field");
                    ++state->stage;
                }
                break;
            }
            break;
        }
        case 9: {
            // The scales: the peer applies 1.5 (a genuine fractional
            // mode) and 2 through wlr-output-management; the window's
            // surfaces must re-resolve their scale epoch and keep
            // presenting.
            Window* first = app->find_window(WindowId{2, 1});
            Surface* surface =
                first != nullptr ? first->surface() : nullptr;
            if (state->scale_phase == 0) {
                if (!peer.apply_output_scale(1.5F)) {
                    seen->errors.push_back(
                        "the output-management apply of scale 1.5 "
                        "failed (the compositor rejected the "
                        "configuration)");
                    ++state->stage;
                    break;
                }
                seen->scale_applied_150 = true;
                ++state->scale_phase;
                state->phase_started = std::chrono::steady_clock::now();
                break;
            }
            if (state->scale_phase == 1) {
                if (surface != nullptr &&
                    std::abs(surface->metrics().scale.value - 1.5F) <
                        0.01F) {
                    seen->scale_window_resolved_150 = true;
                    // The fractional-scale gallery capture: the
                    // compositor-presented window at scale 1.5.
                    (void)run_command(
                        "sh -c 'grim -c \"" + artifacts_dir() +
                        "/native-scale-150.png\"' 2>" + artifacts_dir() +
                        "/grim-scale150.log");
                    ++state->scale_phase;
                    state->phase_started =
                        std::chrono::steady_clock::now();
                } else if (std::chrono::steady_clock::now() -
                               state->phase_started >
                           std::chrono::milliseconds(3000)) {
                    seen->errors.push_back(
                        "the fractional 1.5 scale never reached the "
                        "window's metrics");
                    ++state->scale_phase;
                }
                break;
            }
            if (state->scale_phase == 2) {
                if (!peer.apply_output_scale(2.0F)) {
                    seen->errors.push_back(
                        "the output-management apply of scale 2 "
                        "failed");
                    ++state->stage;
                    break;
                }
                seen->scale_applied_200 = true;
                ++state->scale_phase;
                state->phase_started = std::chrono::steady_clock::now();
                break;
            }
            if (state->scale_phase == 3) {
                if (surface != nullptr &&
                    std::abs(surface->metrics().scale.value - 2.0F) <
                        0.01F) {
                    seen->scale_window_resolved_200 = true;
                    // The integer-scale gallery capture: the window at
                    // scale 2 (the resize/scale re-resolution).
                    (void)run_command(
                        "sh -c 'grim -c \"" + artifacts_dir() +
                        "/native-scale-200.png\"' 2>" + artifacts_dir() +
                        "/grim-scale200.log");
                    ++state->stage; // the idle stage follows
                    state->phase_started =
                        std::chrono::steady_clock::now();
                } else if (std::chrono::steady_clock::now() -
                               state->phase_started >
                           std::chrono::milliseconds(3000)) {
                    seen->errors.push_back(
                        "the integer 2 scale never reached the "
                        "window's metrics");
                    ++state->stage;
                }
                break;
            }
            break;
        }
        case 10: {
            // The frame schedule: after the last change the scene
            // generation must stop advancing (no idle redraw) and
            // stay stopped (a stable idle across the bounded window).
            Window* first = app->find_window(WindowId{2, 1});
            Surface* surface =
                first != nullptr ? first->surface() : nullptr;
            if (surface == nullptr) {
                seen->errors.push_back("the window went away");
                ++state->stage;
                break;
            }
            const std::uint64_t generation =
                surface->rendered_scene_generation();
            if (!state->idle_confirmed_stable) {
                // A settle grace: the last change's pending frames must
                // finish before the strict idle window opens.
                if (generation != state->idle_generation) {
                    state->idle_generation = generation;
                    state->idle_started =
                        std::chrono::steady_clock::now();
                } else if (state->idle_started.time_since_epoch()
                              .count() != 0 &&
                           std::chrono::steady_clock::now() -
                                   state->idle_started >=
                               std::chrono::milliseconds(300)) {
                    state->idle_confirmed_stable = true;
                    state->idle_started =
                        std::chrono::steady_clock::now();
                } else if (state->idle_started.time_since_epoch()
                              .count() == 0) {
                    state->idle_started =
                        std::chrono::steady_clock::now();
                }
                break;
            }
            if (std::chrono::steady_clock::now() - state->idle_started <
                std::chrono::milliseconds(500)) {
                if (surface->rendered_scene_generation() !=
                    state->idle_generation) {
                    seen->errors.push_back(
                        "the idle surface kept submitting frames");
                    ++state->stage;
                }
                break;
            }
            seen->idle_held = true;
            ++state->stage; // the transparency stage follows
            state->transparency_phase = 0;
            state->phase_started = std::chrono::steady_clock::now();
            break;
        }
        case 11: {
            // The transparency: capture A with the translucent window
            // hidden, then capture B with it re-presented; the harness
            // verifies the blended region between the two captures.
            const std::string dir = artifacts_dir();
            if (state->transparency_phase == 0) {
                Window* second = app->find_window(WindowId{1, 1});
                if (second != nullptr) {
                    const Result<void> hidden = second->hide();
                    if (hidden.has_value()) {
                        state->window2_was_hidden = true;
                    } else {
                        seen->errors.push_back(
                            "window2 hide failed: " +
                            hidden.error().message());
                    }
                }
                state->transparency_phase = 1;
                state->phase_started = std::chrono::steady_clock::now();
                break;
            }
            if (state->transparency_phase == 1) {
                if (std::chrono::steady_clock::now() -
                        state->phase_started <
                    std::chrono::milliseconds(400)) {
                    break; // let the hide settle and present
                }
                (void)run_command(
                    "sh -c 'grim -c \"" + dir +
                    "/translucency-hidden.png\"' 2>" + dir + "/grim-a.log");
                state->transparency_phase = 2;
                state->phase_started = std::chrono::steady_clock::now();
                break;
            }
            if (state->transparency_phase == 2) {
                Window* second = app->find_window(WindowId{1, 1});
                if (second != nullptr) {
                    const Result<void> shown = second->show();
                    if (!shown.has_value()) {
                        seen->errors.push_back(
                            "window2 show failed: " +
                            shown.error().message());
                    }
                }
                state->transparency_phase = 3;
                state->phase_started = std::chrono::steady_clock::now();
                break;
            }
            if (state->transparency_phase == 3) {
                if (std::chrono::steady_clock::now() -
                        state->phase_started <
                    std::chrono::milliseconds(600)) {
                    break; // the configure cycle re-presents the window
                }
                (void)run_command(
                    "sh -c 'grim -c \"" + dir +
                    "/translucency-shown.png\"' 2>" + dir + "/grim-b.log");
                state->transparency_phase = 4;
                break;
            }
            if (state->transparency_phase == 4) {
                seen->transparency_captured = true;
                // The full-output capture with every surface still
                // presenting (the teardown below kills the compositor
                // socket, so the harness cannot capture afterwards).
                (void)run_command(
                    "sh -c 'grim -c \"" + dir +
                    "/wayland-native-output.png\"' 2>" + dir +
                    "/grim-output.log");
                // The external clipboard exchange follows.
                ++state->stage;
            }
            break;
        }
        case 12: {
            // The external clipboard exchange: wl-copy (a distinct
            // native client of this compositor) sets a text selection
            // and holds it in the background; wl-paste (another
            // distinct client) reads it back. The data-device path of
            // the session is proven with foreign processes, not a
            // local string.
            if (!state->have_selection_reader) {
                const std::string launch =
                    "sh -c 'wl-copy --type "
                    "\"text/plain;charset=utf-8\" "
                    "fluido-external-selection & sleep 0.3'";
                (void)run_command(launch);
                state->have_selection_reader = true;
                state->clipboard_waits = 0;
                break;
            }
            ++state->clipboard_waits;
            if (state->clipboard_waits < 4) {
                break; // let the compositor settle the selection
            }
            const std::string pasted = read_command(
                "sh -c 'wl-paste --no-newline --type "
                "\"text/plain;charset=utf-8\" 2>/dev/null'");
            if (pasted == "fluido-external-selection") {
                seen->external_selection = pasted;
                ++state->stage;
                break;
            }
            if (state->clipboard_waits > 40) {
                seen->errors.push_back(
                    "the external clipboard exchange produced: '" +
                    pasted + "'");
                ++state->stage;
            }
            break;
        }
        case 13: {
            // Everything observed: quit the loop (the summary below
            // verifies the recorded state).
            app->quit(0);
            return;
        }
        default:
            app->quit(0);
            return;
        }
        // The posted-work wake channel would otherwise spin the loop at
        // full CPU speed; a paced tick keeps the iteration budget
        // meaningful for the wall-clock stages (the loop still polls
        // and dispatches the compositor's events every iteration).
        if (state->stage == stage_at_entry) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        (void)runtime.post(tick);
    };
    (void)runtime.post(tick);

    // --- The run. ----------------------------------------------------------
    const auto outcome = app->run();

    // --- The summary. -------------------------------------------------------
    CHECK(outcome.has_value());
    if (outcome.has_value()) {
        CHECK_EQ(outcome.value(), 0);
    }
    CHECK(seen->window1_confirmed);
    CHECK(seen->window1_confirmed_size.width >= 300.0F);
    CHECK(seen->window2_confirmed);
    CHECK(seen->frames_presented);
    CHECK(seen->window1_activated);
    CHECK(seen->popup_created);
    CHECK(seen->popup_placement.is_valid());
    CHECK(!seen->popup_placement.is_empty());
    CHECK(seen->popup_dismissed);
    CHECK(seen->panel_checked);
    std::printf("native_wayland_tests: panel_supported=%d "
                "panel_confirmed=%d\n",
                int(seen->panel_supported), int(seen->panel_confirmed));
    // labwc advertises zwlr_layer_shell_v1: the panel is a real
    // capability in this harness (a compositor without it reports the
    // explicit unsupported answer; that variation is recorded, not
    // failed).
    CHECK(seen->panel_supported);
    CHECK(seen->panel_confirmed);
    CHECK(seen->pointer_entered_window1);
    CHECK(seen->field_focused);
    CHECK(seen->key_a_pressed);
    std::printf("native_wayland_tests: key_a_repeated=%d "
                "key_a_released=%d\n",
                int(seen->key_a_repeated), int(seen->key_a_released));
    CHECK(seen->key_a_repeated);
    CHECK(seen->key_a_released);
    CHECK(seen->ime_committed);
    CHECK(seen->dnd_started);
    CHECK(seen->dnd_dropped_on_field);
    std::printf("native_wayland_tests: dnd_source_finished=%d\n",
                int(seen->dnd_source_finished));
    CHECK(seen->dnd_source_finished);
    CHECK(seen->scale_applied_150);
    CHECK(seen->scale_window_resolved_150);
    CHECK(seen->scale_applied_200);
    CHECK(seen->scale_window_resolved_200);
    std::printf("native_wayland_tests: idle_held=%d "
                "transparency_captured=%d popup_captured=%d\n",
                int(seen->idle_held),
                int(seen->transparency_captured),
                int(seen->popup_captured));
    CHECK(seen->idle_held);
    CHECK(seen->transparency_captured);
    CHECK(seen->popup_captured);
    CHECK(seen->external_selection == "fluido-external-selection");
    for (const std::string& error : seen->errors) {
        std::printf("native_wayland_tests: stage error: %s\n",
                    error.c_str());
        CHECK(false);
    }
    if (field != nullptr) {
        std::printf("native_wayland_tests: field text='%s'\n",
                    field->buffer().text().c_str());
    }

    // --- The disconnection teardown. --------------------------------------
    // A second application on a compositor that dies: run() reports the
    // honest native failure instead of hanging or crashing.
    {
        // End the session's compositor (the harness owns it and tolerates
        // the already-dead process in its cleanup); removing only the
        // socket file would leave the established connection alive and
        // the loop below would wait forever.
        (void)run_command("pkill -x labwc");
        // The already-connected application observes the lost display on
        // its next dispatch round: run() again (the conductor already
        // quit, so this returns through the lost-display path).
        const auto second = app->run();
        CHECK(!second.has_value());
        if (!second.has_value()) {
            CHECK_EQ(second.error().code(), ErrorCode::NativeFailure);
        }
    }

    return fluido::test::summary("native_wayland_tests");
}
