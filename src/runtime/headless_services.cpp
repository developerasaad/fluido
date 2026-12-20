// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The deterministic host services of the HeadlessHost
// (headless_services.hpp).

#include "headless_services.hpp"

#include <utility>

namespace fluido {

namespace {

// The bounded payload the deterministic host accepts (matching the
// buffer's own text bound policy without coupling to it).
constexpr std::size_t kMaxClipboardBytes = 1U << 20;

} // namespace

void HeadlessHostServices::drain() {
    if (sink_ == nullptr || pending_read_epoch_ == 0) {
        return;
    }
    const std::uint64_t epoch = pending_read_epoch_;
    pending_read_epoch_ = 0;
    if (clipboard_.empty()) {
        sink_->complete_clipboard_read(
            epoch, std::unexpected(Error(
                          ErrorCode::InvalidState,
                          "HeadlessHostServices: the clipboard is empty")));
        return;
    }
    ClipboardPayload payload;
    payload.mime_type = "text/plain;charset=utf-8";
    payload.data = clipboard_;
    sink_->complete_clipboard_read(epoch, std::move(payload));
}

void HeadlessHostServices::set_clipboard_text(std::string text) {
    clipboard_ = std::move(text);
}

const std::optional<ImeState>& HeadlessHostServices::ime_state(
    SurfaceId surface) const {
    static const std::optional<ImeState> kNone;
    const auto found = records_.find(surface);
    return found != records_.end() ? found->second.last_ime : kNone;
}

std::uint32_t HeadlessHostServices::semantic_publications(
    SurfaceId surface) const {
    const auto found = records_.find(surface);
    return found != records_.end() ? found->second.semantics_publications
                                   : 0;
}

Result<void> HeadlessHostServices::deliver_ime_update(
    SurfaceId surface, const TextBuffer::ImeUpdate& update) {
    if (sink_ == nullptr || sink_->surface() != surface) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "HeadlessHostServices::deliver_ime_update: the surface has "
            "no focused editing session"));
    }
    sink_->apply_ime_update(update);
    return {};
}

Result<void> HeadlessHostServices::request_clipboard_write(
    const ClipboardWrite& write) {
    if (write.text_utf8.size() > kMaxClipboardBytes) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "HeadlessHostServices::request_clipboard_write: the payload "
            "exceeds the bounded size"));
    }
    clipboard_ = write.text_utf8;
    return {};
}

Result<void> HeadlessHostServices::request_clipboard_read(
    const ClipboardRead& read) {
    if (sink_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "HeadlessHostServices::request_clipboard_read: no session is "
            "registered to receive the completion"));
    }
    pending_read_epoch_ = read.request_epoch;
    return {};
}

void HeadlessHostServices::cancel_pending() { pending_read_epoch_ = 0; }

void HeadlessHostServices::set_sink(HostServiceSink* sink) {
    if (sink_ != nullptr && sink_ != sink) {
        pending_read_epoch_ = 0; // the previous session's transfers cancel
    }
    sink_ = sink;
}

Result<void> HeadlessHostServices::request_drag_start(const DragStart&) {
    // Drag and drop is a genuinely native operation; the deterministic
    // host honestly reports it unsupported.
    return std::unexpected(Error(
        ErrorCode::Unsupported,
        "HeadlessHostServices::request_drag_start: the headless host "
        "does not provide drag and drop"));
}

void HeadlessHostServices::publish_ime_state(SurfaceId surface,
                                             const ImeState& state) {
    records_[surface].last_ime = state;
}

void HeadlessHostServices::publish_semantics(SurfaceId surface,
                                             const SemanticSnapshot&,
                                             const SemanticDelta&) {
    records_[surface].semantics_publications += 1;
}

bool HeadlessHostServices::has_ime() const noexcept {
    // The headless host has no composing input method: the basic keyboard
    // path only (the host drives IME updates for tests through the same
    // model path).
    return false;
}

bool HeadlessHostServices::has_clipboard() const noexcept { return true; }

} // namespace fluido
