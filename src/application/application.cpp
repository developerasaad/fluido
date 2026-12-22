// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/application/application.hpp>

#include <algorithm>
#include <chrono>
#include <utility>

#include "impl.hpp"

namespace fluido {

// --- The seat events --------------------------------------------------------

void AppSeatEvents::dispatch_input(wl_surface* surface,
                                   const InputEvent& event) {
    Surface* target = impl_->runtime_surface_of(surface);
    if (target != nullptr) {
        target->dispatch(event);
    }
}

void AppSeatEvents::keyboard_focus(wl_surface* surface, bool focused) {
    // The keyboard focus transition retargets every seat's IME adapter:
    // the losing surface's publication disables before the next enable
    // arrives (the protocol's enable/disable is per surface).
    for (const auto& seat : impl_->seats) {
        if (seat->text_input.available() && !focused) {
            seat->text_input.publish_state(nullptr, false, {});
        }
    }
    (void)surface;
}

// --- The native host services ------------------------------------------------

Result<void> NativeHostServices::request_clipboard_write(
    const ClipboardWrite& write) {
    if (write.text_utf8.empty() ||
        write.text_utf8.size() > linux_host::kMaxTransferBytes) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "request_clipboard_write: the payload needs the bounded "
            "size"));
    }
    SeatHost* host = impl_->focused_seat();
    if (host == nullptr) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "request_clipboard_write: the compositor has no usable "
            "seat"));
    }
    // The serial of the seat's latest observed interaction scopes the
    // ownership change (never a fabricated one).
    return host->clipboard.set_selection(
        write.mime_types, write.text_utf8, host->seat.last_serial());
}

Result<void> NativeHostServices::request_clipboard_read(
    const ClipboardRead& read) {
    SeatHost* host = impl_->focused_seat();
    if (host == nullptr) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "request_clipboard_read: the compositor has no usable "
            "seat"));
    }
    const std::uint64_t epoch = read.request_epoch;
    return host->clipboard.request_read(
        read.accept_mime_types,
        [this, epoch](
            Result<linux_host::ClipboardChannel::Payload> payload) {
            if (sink_ == nullptr) {
                return;
            }
            if (payload.has_value()) {
                sink_->complete_clipboard_read(
                    epoch, ClipboardPayload{payload->mime_type,
                                            payload->data});
            } else {
                sink_->complete_clipboard_read(
                    epoch, std::unexpected(payload.error()));
            }
        });
}

void NativeHostServices::cancel_pending() {
    for (const auto& seat : impl_->seats) {
        seat->clipboard.cancel_read();
    }
}

Result<void> NativeHostServices::request_drag_start(
    const DragStart& start) {
    SeatHost* host = impl_->focused_seat();
    if (host == nullptr) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "request_drag_start: the compositor has no usable seat"));
    }
    if (!host->seat.pointer_over_ours()) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "request_drag_start: the pointer is not over a surface of "
            "this process"));
    }
    // The drag origin is the window the pointer is over; the compositor
    // requires the serial of the arming press.
    NativeWindow* origin = nullptr;
    for (const auto& window : impl_->windows) {
        if (window->surface.surface() != nullptr &&
            host->seat.last_press_serial() != 0) {
            origin = window.get();
            break;
        }
    }
    if (origin == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "request_drag_start: no window can start a drag"));
    }
    return host->drag.start_drag(
        origin->surface.surface(), start.mime_types, start.text_utf8,
        host->seat.last_press_serial());
}

void NativeHostServices::publish_ime_state(SurfaceId surface,
                                           const ImeState& state) {
    // The wl_surface that drives the focused editable target's surface.
    wl_surface* target = nullptr;
    for (const auto& window : impl_->windows) {
        if (window->runtime_surface == surface) {
            target = window->surface.surface();
        }
    }
    if (target == nullptr) {
        for (const auto& popup : impl_->popups) {
            if (popup->runtime_surface == surface) {
                target = popup->surface.surface();
            }
        }
    }
    if (target == nullptr) {
        for (const auto& panel : impl_->panels) {
            if (panel->runtime_surface == surface) {
                target = panel->surface.surface();
            }
        }
    }
    for (const auto& seat : impl_->seats) {
        if (seat->text_input.available()) {
            seat->text_input.publish_state(target, state.enabled, state);
        }
    }
}

void NativeHostServices::publish_semantics(
    SurfaceId surface, const SemanticSnapshot& snapshot,
    const SemanticDelta& delta) {
    impl_->atspi.publish(surface, snapshot, delta);
}

bool NativeHostServices::has_ime() const noexcept {
    for (const auto& seat : impl_->seats) {
        if (seat->text_input.available()) {
            return true;
        }
    }
    return false;
}

bool NativeHostServices::has_clipboard() const noexcept {
    return impl_->display.capabilities().data_device_manager &&
           !impl_->seats.empty();
}

// --- Application -----------------------------------------------------------------

Application::Application() = default;
Application::~Application() {
    if (impl_ == nullptr) {
        return;
    }
    // The native objects die in role order: the popups (children)
    // before their parents, then the panels, then the seats and the
    // bus providers, and the runtime last.
    impl_->popups.clear();
    impl_->windows.clear();
    impl_->panels.clear();
    impl_->atspi.stop();
    impl_->preferences.stop();
    // The bus adapters are down; their dispatch worker stops last of
    // the bus side.
    impl_->bus_dispatch.stop();
    impl_->seats.clear();
    impl_->runtime.reset();
}

Result<std::unique_ptr<Application>> Application::create(
    ApplicationOptions options) {
    std::unique_ptr<Impl> impl(new Impl());
    impl->options = options;

    // 1. The display connection and the event loop.
    Result<linux_host::WaylandDisplay> connected =
        linux_host::WaylandDisplay::connect(options.wayland_socket);
    if (!connected.has_value()) {
        return std::unexpected(connected.error());
    }
    impl->display = std::move(*connected);
    Result<void> attached = impl->loop.attach(&impl->display);
    if (!attached.has_value()) {
        return std::unexpected(attached.error());
    }

    // 2. The shared engine with the loop's wake channel (the post()
    // contract of the runtime reaches the owner thread through the
    // loop's eventfd).
    RuntimeOptions runtime_options;
    runtime_options.appearance = options.runtime.appearance;
    runtime_options.on_post_wake = [&loop = impl->loop] {
        loop.wake();
    };
    Result<std::unique_ptr<Runtime>> runtime =
        Runtime::create(std::move(runtime_options));
    if (!runtime.has_value()) {
        return std::unexpected(runtime.error());
    }
    impl->runtime = std::move(*runtime);
    detail::HostServiceLink::install(*impl->runtime, &impl->services);

    // 3. The seats with their clipboard, drag and IME adapters; the
    //    text-input delivery resolves the window of the focused
    //    surface and hands the update to the registered session sink.
    for (const linux_host::SeatGlobal& global : impl->display.seats()) {
        auto host = std::make_unique<SeatHost>();
        // The toolkit seat numbers run from one (InputSeatId reserves
        // zero as never issued): the count of already-attached seats is
        // the index of the NEXT seat, plus one.
        Result<void> bound = host->seat.attach(
            &impl->display, global.seat,
            static_cast<std::uint32_t>(impl->seats.size()) + 1,
            &impl->seat_events);
        if (!bound.has_value()) {
            continue; // the seat is unusable this session; honest skip
        }
        Result<void> channel = host->clipboard.attach(
            &impl->display, &host->seat, &impl->loop);
        if (channel.has_value()) {
            host->drag.attach(&host->clipboard);
            host->clipboard.attach_drag(&host->drag);
            // A completed drop reaches the session of its surface through
            // the checked sink (the same identity-checked delivery as the
            // IME updates; the fd pump of the payload runs on this loop
            // thread, the owner thread, so the delivery is synchronous
            // with the protocol event).
            host->drag.on_drop_delivered =
                [impl = impl.get()](wl_surface* surface,
                                    linux_host::DragDrop::Drop payload) {
                    const SurfaceId target = impl->surface_id_of(surface);
                    HostServiceSink* sink = impl->services.sink();
                    if (!target.is_valid() || sink == nullptr) {
                        return;
                    }
                    if (sink->surface() == target) {
                        sink->deliver_drop(DragDrop{
                            Point{payload.x, payload.y},
                            {payload.mime_type}, payload.data});
                    }
                };
        }
        if (impl->display.text_input_manager() != nullptr) {
            (void)host->text_input.attach(
                &impl->display, &host->seat,
                [impl = impl.get()](wl_surface* surface,
                                    const TextBuffer::ImeUpdate& update) {
                    const SurfaceId target =
                        impl->surface_id_of(surface);
                    HostServiceSink* sink = impl->services.sink();
                    if (!target.is_valid() || sink == nullptr) {
                        return;
                    }
                    // The update belongs to the registered session of
                    // that surface only (the checked identity).
                    if (sink->surface() == target) {
                        sink->apply_ime_update(update);
                    }
                });
        }
        impl->seats.push_back(std::move(host));
    }

    // 4. The GLib dispatch worker of the platform's bus adapters: the
    //    portal subscription and the served AT-SPI interfaces dispatch
    //    on its main context (the Wayland loop owns this thread).
    Result<void> dispatch_started = impl->bus_dispatch.start();
    if (!dispatch_started.has_value()) {
        return std::unexpected(dispatch_started.error());
    }

    // 5. The appearance preference discovery: the portal's color-scheme
    //    follows every window without an explicit option; absent
    //    services keep the deterministic default (no fake preference).
    (void)impl->preferences.start(
        impl->bus_dispatch,
        [impl = impl.get(),
         runtime = impl->runtime.get()](ColorAppearance appearance) {
            // The portal's SettingChanged arrives on the GLib dispatch
            // worker; the appearance applies on the owner thread
            // through the runtime's posted-work boundary.
            (void)runtime->post([impl, appearance](Runtime&) {
                impl->apply_system_appearance(appearance);
            });
        });

    // 6. The AT-SPI provider: the checked action dispatch routes
    //    through the runtime's posted-work boundary (the bus worker
    //    thread never mutates the tree); an absent accessibility bus
    //    or registry is an honest, reported state, not a failure of
    //    the application.
    (void)impl->atspi.start(
        impl->bus_dispatch,
        linux_host::atspi::AtspiAdapter::Options{
            "Fluido", "Fluido", "0.1", "C"},
        [runtime = impl->runtime.get()](
            SurfaceId surface, const AccessibilityAction& action) {
            (void)runtime->post([surface, action](Runtime& owner) {
                Surface* target = owner.find_surface(surface);
                if (target != nullptr) {
                    (void)target->dispatch_accessibility(action);
                }
            });
        });

    std::unique_ptr<Application> app(new Application());
    app->impl_ = std::move(impl);
    return app;
}

Runtime& Application::runtime() noexcept {
    return *impl_->runtime;
}

Result<int> Application::run() {
    if (impl_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState, "run: no application"));
    }
    impl_->quit = false;
    while (!impl_->quit && !impl_->display.lost()) {
        const int timeout = impl_->poll_timeout_ms();
        if (!impl_->loop.dispatch_once(timeout)) {
            break; // the connection ended; the teardown below is orderly
        }
        impl_->runtime->run_posts();
        impl_->pump_seats();
        impl_->pump_native_surfaces();
        if (impl_->options.quit_on_last_window_close &&
            impl_->windows.empty() && impl_->popups.empty() &&
            impl_->panels.empty()) {
            break;
        }
    }
    if (impl_->display.lost()) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "run: the Wayland connection was lost"));
    }
    return impl_->exit_code;
}

void Application::quit(int exit_code) {
    if (impl_ != nullptr) {
        impl_->exit_code = exit_code;
        impl_->quit = true;
        impl_->loop.wake();
    }
}

// --- The Impl loop pieces ---------------------------------------------------------

NativeWindow* Application::Impl::find_window(WindowId id) {
    for (const auto& window : windows) {
        if (window->id == id) {
            return window.get();
        }
    }
    return nullptr;
}

NativePopup* Application::Impl::find_popup(PopupId id) {
    for (const auto& popup : popups) {
        if (popup->id == id) {
            return popup.get();
        }
    }
    return nullptr;
}

NativePanel* Application::Impl::find_panel(PanelId id) {
    for (const auto& panel : panels) {
        if (panel->id == id) {
            return panel.get();
        }
    }
    return nullptr;
}

SurfaceId Application::Impl::surface_id_of(wl_surface* surface) const {
    const auto found = by_surface.find(surface);
    if (found == by_surface.end()) {
        return SurfaceId{};
    }
    switch (found->second.kind) {
    case SurfaceHostObject::Kind::Window:
        return static_cast<const NativeWindow*>(
                   found->second.object)
            ->runtime_surface;
    case SurfaceHostObject::Kind::Popup:
        return static_cast<const NativePopup*>(
                   found->second.object)
            ->runtime_surface;
    case SurfaceHostObject::Kind::Panel:
        return static_cast<const NativePanel*>(
                   found->second.object)
            ->runtime_surface;
    }
    return SurfaceId{};
}

Surface* Application::Impl::runtime_surface_of(wl_surface* surface) {
    const SurfaceId id = surface_id_of(surface);
    return id.is_valid() ? runtime->find_surface(id) : nullptr;
}

SeatHost* Application::Impl::focused_seat() {
    if (seats.empty()) {
        return nullptr;
    }
    for (const auto& seat : seats) {
        if (seat->seat.has_keyboard()) {
            return seat.get();
        }
    }
    return seats.front().get();
}

void Application::Impl::apply_system_appearance(
    ColorAppearance appearance) {
    for (const auto& window : windows) {
        if (window->explicit_appearance) {
            continue;
        }
        Surface* target = runtime->find_surface(window->runtime_surface);
        if (target != nullptr) {
            AppearancePreferences resolved = window->appearance;
            resolved.color_appearance = appearance;
            target->set_appearance(resolved);
        }
    }
}

void Application::Impl::pump_seats() {
    const MonotonicTime now = linux_host::monotonic_now();
    for (const auto& seat : seats) {
        seat->seat.pump_repeats(now);
        seat->clipboard.drop_finished_transfers();
    }
}

void Application::Impl::pump_native_surfaces() {
    // The three registries share one pass shape: apply pending
    // configures (acknowledge, resolve the metrics epoch, reconfigure
    // the presentation target), render the frame-ready surfaces with
    // outstanding work under the compositor's callback pacing, and
    // retire the closed ones in protocol order. The first frame of a
    // newly configured surface renders without arming a callback first:
    // a compositor delivers the frame callback only after a commit, so
    // an armed-but-never-committed surface would wait forever (the
    // render path arms after submitting, which paces the next frame).
    for (auto it = windows.begin(); it != windows.end(); ++it) {
        NativeWindow& window = **it;
        if (window.role.configure_pending()) {
            window.role.acknowledge_configure();
            // The confirmed logical size is already client-resolved: a
            // zero "client chooses" dimension kept the last concrete
            // value or the window's own fallback at the role owner.
            const auto& confirmed = window.role.confirmed();
            Size logical(static_cast<float>(confirmed.width),
                         static_cast<float>(confirmed.height));
            if (window.presentation.has_value()) {
                std::uint32_t epoch = 0;
                (void)window.presentation->apply_configure(logical,
                                                           epoch);
                window.last_scale_epoch =
                    window.surface.scale_state().epoch;
            }
        } else if (window.presentation.has_value() &&
                   window.surface.scale_state().epoch !=
                       window.last_scale_epoch) {
            // The compositor changed the preferred scale without a new
            // xdg configure (the xdg protocol's logical size and the
            // buffer scale are separate state; the scale change on
            // output moves is exactly this path): the metrics and the
            // presentation target re-resolve at the confirmed logical
            // size, exactly as a configure-driven resolution would.
            window.last_scale_epoch =
                window.surface.scale_state().epoch;
            const auto& confirmed = window.role.confirmed();
            Size logical(static_cast<float>(confirmed.width),
                         static_cast<float>(confirmed.height));
            std::uint32_t epoch = 0;
            (void)window.presentation->apply_configure(logical, epoch);
        }
        if (window.presentation.has_value() &&
            (!window.surface.frame_callback_pending() ||
             window.surface.take_frame_ready())) {
            Surface* target =
                runtime->find_surface(window.runtime_surface);
            if (target != nullptr &&
                (target->schedule().work_pending ||
                 !target->metrics().is_configured())) {
                (void)window.presentation->render_frame(false);
                window.surface.arm_frame_callback();
            }
        }
    }
    for (auto it = popups.begin(); it != popups.end();) {
        NativePopup& popup = **it;
        if (popup.role.dismissed()) {
            by_surface.erase(popup.surface.surface());
            (void)runtime->destroy_surface(popup.runtime_surface);
            atspi.retract(popup.runtime_surface);
            it = popups.erase(it);
            continue;
        }
        // The popup's role acknowledges its own xdg_surface configure;
        // the pump applies the compositor-confirmed placement once per
        // placement change (the presentation target does not recreate
        // for unchanged extents).
        const auto& placement = popup.role.placement();
        const bool placement_changed =
            placement.valid &&
            (placement.width != popup.applied_width ||
             placement.height != popup.applied_height);
        if (placement_changed && popup.presentation.has_value()) {
            std::uint32_t epoch = 0;
            (void)popup.presentation->apply_configure(
                Size{static_cast<float>(placement.width),
                     static_cast<float>(placement.height)},
                epoch);
            popup.applied_width = placement.width;
            popup.applied_height = placement.height;
        }
        if (popup.presentation.has_value() &&
            (!popup.surface.frame_callback_pending() ||
             popup.surface.take_frame_ready())) {
            Surface* target =
                runtime->find_surface(popup.runtime_surface);
            if (target != nullptr && target->schedule().work_pending) {
                (void)popup.presentation->render_frame(false);
                popup.surface.arm_frame_callback();
            }
        }
        ++it;
    }
    for (auto it = panels.begin(); it != panels.end();) {
        NativePanel& panel = **it;
        if (panel.role.closed()) {
            by_surface.erase(panel.surface.surface());
            (void)runtime->destroy_surface(panel.runtime_surface);
            atspi.retract(panel.runtime_surface);
            it = panels.erase(it);
            continue;
        }
        if (panel.role.configure_pending()) {
            panel.role.acknowledge_configure();
            const auto& confirmed = panel.role.confirmed();
            if (confirmed.valid && panel.presentation.has_value()) {
                std::uint32_t epoch = 0;
                (void)panel.presentation->apply_configure(
                    Size{static_cast<float>(confirmed.width),
                         static_cast<float>(confirmed.height)},
                    epoch);
                panel.last_scale_epoch =
                    panel.surface.scale_state().epoch;
            }
            panel.surface.arm_frame_callback();
        } else if (panel.presentation.has_value() &&
                   panel.surface.scale_state().epoch !=
                       panel.last_scale_epoch) {
            // The same preferred-scale re-resolution as the windows: the
            // layer configure and the buffer scale are separate state.
            panel.last_scale_epoch =
                panel.surface.scale_state().epoch;
            const auto& confirmed = panel.role.confirmed();
            if (confirmed.valid) {
                std::uint32_t epoch = 0;
                (void)panel.presentation->apply_configure(
                    Size{static_cast<float>(confirmed.width),
                         static_cast<float>(confirmed.height)},
                    epoch);
            }
            panel.surface.arm_frame_callback();
        }
        if (panel.presentation.has_value() &&
            (!panel.surface.frame_callback_pending() ||
             panel.surface.take_frame_ready())) {
            Surface* target =
                runtime->find_surface(panel.runtime_surface);
            if (target != nullptr && target->schedule().work_pending) {
                (void)panel.presentation->render_frame(false);
                panel.surface.arm_frame_callback();
            }
        }
        ++it;
    }
}

int Application::Impl::poll_timeout_ms() const {
    // The earliest deadline of any surface's schedule or keyboard repeat
    // bounds the poll; outstanding work means an immediate iteration,
    // and nothing at all blocks on the compositor or the wake channel.
    const MonotonicTime now = linux_host::monotonic_now();
    bool has_deadline = false;
    std::int64_t best_ns = 0;
    bool work = false;
    const auto consider = [&](std::optional<MonotonicTime> deadline) {
        if (!deadline.has_value()) {
            return;
        }
        const std::int64_t remaining =
            deadline->count_nanoseconds() - now.count_nanoseconds();
        if (remaining <= 0) {
            work = true;
        }
        if (!has_deadline || remaining < best_ns) {
            has_deadline = true;
            best_ns = remaining;
        }
    };
    const auto schedule_of = [&](SurfaceId id) {
        Surface* target = runtime->find_surface(id);
        if (target == nullptr) {
            return;
        }
        const FrameSchedule schedule = target->schedule();
        work = work || schedule.work_pending;
        consider(schedule.deadline);
    };
    for (const auto& window : windows) {
        schedule_of(window->runtime_surface);
    }
    for (const auto& popup : popups) {
        schedule_of(popup->runtime_surface);
    }
    for (const auto& panel : panels) {
        schedule_of(panel->runtime_surface);
    }
    for (const auto& seat : seats) {
        consider(seat->seat.repeat_deadline());
    }
    if (work) {
        return 0;
    }
    if (!has_deadline) {
        return -1;
    }
    const std::int64_t ms = (best_ns + 999'999) / 1'000'000;
    return static_cast<int>(std::clamp<std::int64_t>(ms, 0, 1000));
}

} // namespace fluido
