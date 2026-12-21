// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private runtime domain header: the typed host-operation contracts of
// ARCHITECTURE.txt section 9.1. A host (headless or native) implements
// HostServices; surfaces reach clipboard, IME and semantic publication
// through these narrow types. No platform protocol object crosses this
// boundary, and neither text nor UI imports any host type.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <fluido/accessibility/semantics.hpp>
#include <fluido/foundation/error.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/text/text_buffer.hpp>

namespace fluido {

class Runtime;

// --- Clipboard ---------------------------------------------------------------

// One clipboard write: the UTF-8 text payload and the offered MIME types
// (the initial toolkit exchanges text; further MIME data joins with real
// consumers). Sensitive content never reaches a write: the editing
// policy refuses copy/cut before a request is issued.
struct ClipboardWrite {
    std::string text_utf8;
    std::vector<std::string> mime_types{"text/plain;charset=utf-8"};
};

// One clipboard read request: the issuing session's request epoch (a
// completion that no longer matches is rejected) and the accepted MIME
// types.
struct ClipboardRead {
    std::uint64_t request_epoch = 0;
    std::vector<std::string> accept_mime_types{"text/plain;charset=utf-8"};
};

// One completed clipboard read: the chosen MIME type and its bounded data.
struct ClipboardPayload {
    std::string mime_type;
    std::string data;
};

// --- Drag and drop ---------------------------------------------------------------

// A drag the UI asks the host to start (genuinely native; the headless
// host honestly reports Unsupported).
struct DragStart {
    std::vector<std::string> mime_types;
    std::string text_utf8;
    Point origin{}; // surface-local position where the drag starts
};

// A drop delivered to a surface: the position and the offered MIME data.
struct DragDrop {
    Point position{};
    std::vector<std::string> mime_types;
    std::string text_utf8;
};

// --- IME -------------------------------------------------------------------------

// The IME state of one surface's focused editable target, published
// while editing is active. `caret_rect` is in surface-local logical
// coordinates; unknown when the target cannot report it.
struct ImeState {
    bool enabled = false;
    TextBuffer::Purpose content_purpose = TextBuffer::Purpose::Normal;
    TextBuffer::Hints content_hints{};
    Rect caret_rect{};
    bool caret_rect_known = false;
    std::optional<TextBuffer::Surrounding> surrounding;
};

// --- The host contract -------------------------------------------------------------

// The sink receiving asynchronous host completions at the host's safe
// boundary; the surface's editing session implements it. The host
// delivers only the operations the session itself requested.
class HostServiceSink {
public:
    virtual ~HostServiceSink() = default;

    // The surface whose session this sink is (completions belong to it).
    virtual SurfaceId surface() const noexcept = 0;

    // A completed clipboard read for the session's outstanding request;
    // `request_epoch` identifies which request completed.
    virtual void complete_clipboard_read(
        std::uint64_t request_epoch,
        Result<ClipboardPayload> payload) = 0;
    // One IME update (the text-input done-event order) for the focused
    // editable target.
    virtual void apply_ime_update(const TextBuffer::ImeUpdate& update) = 0;
    // A drop the compositor delivered onto the session's surface (an
    // external drag source provides the payload; the position is the
    // release point in the surface's local logical coordinates). Host-
    // initiated like the IME updates: not the completion of a session
    // request. A session without a focused editable target ignores it.
    virtual void deliver_drop(const DragDrop& drop) = 0;
};

class HostServices {
public:
    virtual ~HostServices() = default;

    // Clipboard. The write hands the payload's ownership to the host; a
    // genuine system clipboard is a host capability (has_clipboard()).
    virtual Result<void> request_clipboard_write(
        const ClipboardWrite& write) = 0;
    // The read completes asynchronously through the registered sink.
    virtual Result<void> request_clipboard_read(
        const ClipboardRead& read) = 0;
    // Cancels the sink's pending asynchronous operations; called when a
    // session ends or its surface goes away.
    virtual void cancel_pending() = 0;
    // Registers (or with null, unregisters) the completion sink.
    virtual void set_sink(HostServiceSink* sink) = 0;

    // Drag and drop. The headless host reports Unsupported; the native
    // host implements the real protocol in its phase.
    virtual Result<void> request_drag_start(const DragStart& start) = 0;

    // IME state publication of one surface.
    virtual void publish_ime_state(SurfaceId surface,
                                    const ImeState& state) = 0;

    // Semantic publication: the committed snapshot and its delta, even
    // when no visual frame was necessary.
    virtual void publish_semantics(SurfaceId surface,
                                    const SemanticSnapshot& snapshot,
                                    const SemanticDelta& delta) = 0;

    // Honest capability reporting (ARCHITECTURE.txt section 9.1): a host
    // without a composing IME reports the basic keyboard path only.
    virtual bool has_ime() const noexcept = 0;
    virtual bool has_clipboard() const noexcept = 0;
};

namespace detail {

// The private runtime seam that installs and resolves a host's services
// (the public runtime header names only this opaque class).
class HostServiceLink {
public:
    static void install(Runtime& runtime, HostServices* services);
    static HostServices* services_of(Runtime& runtime);
};

} // namespace detail

} // namespace fluido
