// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private runtime domain header: the focused editing session of one
// surface (IMPLEMENTATION.txt section 11.1). Binds the focused editable
// view's TextBuffer through the live checked identity, translates
// keyboard input into editing commands (the genuine basic-keyboard
// fallback for hosts without a composing IME), mediates clipboard and
// IME host-service requests and rejects stale asynchronous completions by
// the session epoch.

#include <cstdint>

#include "host_services.hpp"

#include "../ui/focus_scope.hpp"
#include "../ui/tree.hpp"

#include <fluido/input/event.hpp>

namespace fluido {

class Runtime;
class TextBuffer;
class View;

class EditingSession : public HostServiceSink {
public:
    // Wires the session to the surface's own tree/focus (same lifetime)
    // and its runtime (host services resolved per use).
    void set_context(ViewTree& tree, FocusScope& focus, Runtime& runtime,
                     SurfaceId surface);

    // Consumes one keyboard event for the bound editable target; true
    // when the session performed an editing command (the router skips
    // the event then). Non-editing keys (Return, Tab, Escape without a
    // composition) stay on the normal routing path.
    bool try_key_event(const InputEvent& event);

    // Re-binds to the focused editable view or releases the binding;
    // publishes the IME state when the target's observable state changed.
    void sync();

    // One IME update delivered by the host to the focused editable
    // target (the text-input done-event order); the HostServiceSink path
    // is the same model path.
    void apply_ime_update(const TextBuffer::ImeUpdate& update) override;

    // A drop an external drag source delivered onto this session's
    // surface (the same insert path as a completed clipboard paste: the
    // bounded text payload inserts at the caret of the focused editable
    // target; nothing is applicable without one).
    void deliver_drop(const DragDrop& drop) override;

    // Releases the binding: cancels any composition and publishes the
    // disabled IME state.
    void deactivate();

    bool bound() const noexcept { return target_.is_valid(); }
    std::uint64_t session_epoch() const noexcept { return epoch_; }

    // HostServiceSink:
    SurfaceId surface() const noexcept override { return surface_; }
    void complete_clipboard_read(
        std::uint64_t request_epoch,
        Result<ClipboardPayload> payload) override;

private:
    // The live buffer of the bound target (revalidated through the tree;
    // null when the binding is empty or stale).
    TextBuffer* live_buffer();
    View* live_target();
    HostServices* host();

    void release_binding();
    void after_buffer_change(TextBuffer& buffer);
    void publish_ime_state(bool enabled, TextBuffer* buffer, View* target);

    ViewTree* tree_ = nullptr;
    FocusScope* focus_ = nullptr;
    Runtime* runtime_ = nullptr;
    SurfaceId surface_{};

    ViewId target_{};
    std::uint64_t epoch_ = 0; // increments on every binding change
    // The clipboard request awaiting a host completion; zero = none.
    std::uint64_t pending_read_epoch_ = 0;
    // Buffer state revision already published as the IME state.
    std::uint64_t published_revision_ = 0;
    bool ime_enabled_ = false;
};

} // namespace fluido
