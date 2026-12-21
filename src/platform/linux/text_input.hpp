// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private platform/linux header: the zwp_text_input_v3 adapter
// (ARCHITECTURE.txt section 9.2, IMPLEMENTATION.txt section 12.2). One
// text-input object per seat translates the compositor's IME events into
// the runtime's ImeUpdate (the done-event order the TextBuffer applies
// exactly) and publishes the focused editable target's state (content
// type, caret rectangle, bounded surrounding text) through the
// double-buffered commit of the protocol. Absent text-input leaves the
// genuine basic-keyboard path of the editing session.

#include <cstdint>
#include <functional>
#include <optional>

#include <fluido/text/text_buffer.hpp>

#include "../../runtime/host_services.hpp"
#include "seat.hpp"

struct zwp_text_input_v3;

namespace fluido::linux_host {

class TextInputAdapter {
public:
    // The ImeUpdate delivery to the focused editable target (the host glue
    // resolves the window's surface and its editing session).
    using UpdateSink = std::function<void(wl_surface* surface,
                                           const TextBuffer::ImeUpdate&)>;

    TextInputAdapter() = default;
    TextInputAdapter(TextInputAdapter&&) noexcept;
    TextInputAdapter& operator=(TextInputAdapter&&) noexcept;
    ~TextInputAdapter();

    [[nodiscard]] Result<void> attach(WaylandDisplay* display,
                                      WaylandSeat* seat,
                                      UpdateSink sink);

    // Publishes the enabled/disabled state of the focused editable
    // target of the seat's keyboard-focus surface (the ImeState the
    // runtime's host services produced).
    void publish_state(wl_surface* surface, bool enabled,
                       const ImeState& state);

    // The surface currently enabled for this seat's input, or null.
    wl_surface* enabled_surface() const noexcept {
        return enabled_surface_;
    }
    bool available() const noexcept { return input_ != nullptr; }

private:
    friend struct TextInputCallbacks;
    void begin_state();
    void commit_state();
    void deliver_done();

    WaylandDisplay* display_ = nullptr;
    WaylandSeat* seat_ = nullptr;
    zwp_text_input_v3* input_ = nullptr;
    UpdateSink sink_;

    wl_surface* enabled_surface_ = nullptr;
    bool state_dirty_ = false;
    bool enabled_ = false;
    // The double-buffered protocol state applied on commit.
    TextBuffer::Purpose purpose_ = TextBuffer::Purpose::Normal;
    std::uint32_t hints_ = 0;
    bool caret_known_ = false;
    Rect caret_rect_{};
    std::string surrounding_;
    std::uint32_t surrounding_cursor_ = 0;
    // The in-flight IME sequence of the current done event.
    std::uint32_t commit_serial_ = 0;
    bool done_pending_ = false;
    // The done-evaluation buffer: the state the update mutates.
    TextBuffer::ImeUpdate pending_update_;
};

} // namespace fluido::linux_host
