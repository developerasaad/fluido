// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "text_input.hpp"

#include <wayland-client.h>

#include <utility>

#include "display.hpp"

namespace fluido::linux_host {

// The protocol callback prototypes; the listener constants between the
// prototypes and the bodies keep every reference resolvable in order.
struct TextInputCallbacks {
    static void enter(void* data, zwp_text_input_v3*, wl_surface* surface);
    static void leave(void* data, zwp_text_input_v3*, wl_surface* surface);
    static void preedit_string(void* data, zwp_text_input_v3*,
                               const char* text, std::int32_t begin,
                               std::int32_t end);
    static void commit_string(void* data, zwp_text_input_v3*,
                              const char* text);
    static void delete_surrounding_text(void* data, zwp_text_input_v3*,
                                        std::uint32_t before_length,
                                        std::uint32_t after_length);
    static void done(void* data, zwp_text_input_v3*, std::uint32_t serial);
};

namespace {

// The listener struct at host scope: libwayland keeps the pointer.
constexpr zwp_text_input_v3_listener kTextInputListener{
    &TextInputCallbacks::enter,
    &TextInputCallbacks::leave,
    &TextInputCallbacks::preedit_string,
    &TextInputCallbacks::commit_string,
    &TextInputCallbacks::delete_surrounding_text,
    &TextInputCallbacks::done};

// The protocol content purpose of one toolkit Purpose value
// (text-input-unstable-v3 enum values).
std::uint32_t content_purpose_of(TextBuffer::Purpose purpose) {
    switch (purpose) {
    case TextBuffer::Purpose::Alpha:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_ALPHA;
    case TextBuffer::Purpose::Digits:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_DIGITS;
    case TextBuffer::Purpose::Number:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NUMBER;
    case TextBuffer::Purpose::Phone:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PHONE;
    case TextBuffer::Purpose::Url:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_URL;
    case TextBuffer::Purpose::Email:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_EMAIL;
    case TextBuffer::Purpose::Name:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NAME;
    case TextBuffer::Purpose::Password:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD;
    case TextBuffer::Purpose::Pin:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PIN;
    case TextBuffer::Purpose::Date:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_DATE;
    case TextBuffer::Purpose::Time:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_TIME;
    case TextBuffer::Purpose::DateTime:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_DATETIME;
    case TextBuffer::Purpose::Terminal:
        return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_TERMINAL;
    case TextBuffer::Purpose::Normal:
        break;
    }
    return ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL;
}

// The protocol content hints of the toolkit's hint bits.
std::uint32_t content_hints_of(TextBuffer::Hints hints) {
    std::uint32_t result = ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE;
    if (hints.has(TextBuffer::Hint::Completion)) {
        result |= ZWP_TEXT_INPUT_V3_CONTENT_HINT_COMPLETION;
    }
    if (hints.has(TextBuffer::Hint::Spellcheck)) {
        result |= ZWP_TEXT_INPUT_V3_CONTENT_HINT_SPELLCHECK;
    }
    if (hints.has(TextBuffer::Hint::AutoCapitalization)) {
        result |= ZWP_TEXT_INPUT_V3_CONTENT_HINT_AUTO_CAPITALIZATION;
    }
    if (hints.has(TextBuffer::Hint::Lowercase)) {
        result |= ZWP_TEXT_INPUT_V3_CONTENT_HINT_LOWERCASE;
    }
    if (hints.has(TextBuffer::Hint::Uppercase)) {
        result |= ZWP_TEXT_INPUT_V3_CONTENT_HINT_UPPERCASE;
    }
    if (hints.has(TextBuffer::Hint::Titlecase)) {
        result |= ZWP_TEXT_INPUT_V3_CONTENT_HINT_TITLECASE;
    }
    if (hints.has(TextBuffer::Hint::HiddenText)) {
        result |= ZWP_TEXT_INPUT_V3_CONTENT_HINT_HIDDEN_TEXT;
    }
    if (hints.has(TextBuffer::Hint::SensitiveData)) {
        result |= ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA;
    }
    if (hints.has(TextBuffer::Hint::Latin)) {
        result |= ZWP_TEXT_INPUT_V3_CONTENT_HINT_LATIN;
    }
    if (hints.has(TextBuffer::Hint::Multiline)) {
        result |= ZWP_TEXT_INPUT_V3_CONTENT_HINT_MULTILINE;
    }
    return result;
}

} // namespace

void TextInputCallbacks::enter(void*, zwp_text_input_v3*, wl_surface*) {
    // The compositor offers an input method on this surface; the runtime's
    // published state decides enable/disable.
}

void TextInputCallbacks::leave(void* data, zwp_text_input_v3*,
                               wl_surface* surface) {
    auto* self = static_cast<TextInputAdapter*>(data);
    // Focus left the enabled surface: disable and commit the disabled
    // state; the protocol cancels any composition in flight.
    if (self->enabled_surface_ == surface) {
        self->enabled_ = false;
        self->enabled_surface_ = nullptr;
        zwp_text_input_v3_disable(self->input_);
        self->commit_state();
    }
}

void TextInputCallbacks::preedit_string(void* data, zwp_text_input_v3*,
                                        const char* text,
                                        std::int32_t begin,
                                        std::int32_t end) {
    auto* self = static_cast<TextInputAdapter*>(data);
    self->done_pending_ = true;
    self->pending_update_.preedit_text =
        text != nullptr ? std::string(text) : std::string();
    if (begin >= 0 && end >= 0) {
        self->pending_update_.preedit_cursor_begin =
            static_cast<std::uint32_t>(begin);
        self->pending_update_.preedit_cursor_end =
            static_cast<std::uint32_t>(end);
        self->pending_update_.preedit_cursor_hidden = false;
    } else {
        self->pending_update_.preedit_cursor_begin.reset();
        self->pending_update_.preedit_cursor_end.reset();
        self->pending_update_.preedit_cursor_hidden = true;
    }
}

void TextInputCallbacks::commit_string(void* data, zwp_text_input_v3*,
                                       const char* text) {
    auto* self = static_cast<TextInputAdapter*>(data);
    self->done_pending_ = true;
    self->pending_update_.commit_text =
        text != nullptr ? std::string(text) : std::string();
}

void TextInputCallbacks::delete_surrounding_text(
    void* data, zwp_text_input_v3*, std::uint32_t before_length,
    std::uint32_t after_length) {
    auto* self = static_cast<TextInputAdapter*>(data);
    self->done_pending_ = true;
    self->pending_update_.delete_before = before_length;
    self->pending_update_.delete_after = after_length;
}

void TextInputCallbacks::done(void* data, zwp_text_input_v3*,
                              std::uint32_t serial) {
    auto* self = static_cast<TextInputAdapter*>(data);
    // The done serial equals the number of commits already issued; a done
    // of a state we no longer hold is evaluated without changing the
    // current state (the recorded contract). Without any buffered
    // sequence the done carries no update.
    (void)serial;
    if (!self->done_pending_) {
        self->pending_update_ = TextBuffer::ImeUpdate{};
        return;
    }
    self->deliver_done();
}

// --- TextInputAdapter -----------------------------------------------------------

TextInputAdapter::TextInputAdapter(TextInputAdapter&& other) noexcept
    : display_(other.display_),
      seat_(other.seat_),
      input_(other.input_),
      sink_(std::move(other.sink_)),
      enabled_surface_(other.enabled_surface_),
      enabled_(other.enabled_) {
    other.display_ = nullptr;
    other.seat_ = nullptr;
    other.input_ = nullptr;
    other.enabled_surface_ = nullptr;
    other.enabled_ = false;
}

TextInputAdapter& TextInputAdapter::operator=(
    TextInputAdapter&& other) noexcept {
    if (this != &other) {
        this->~TextInputAdapter();
        new (this) TextInputAdapter(std::move(other));
    }
    return *this;
}

TextInputAdapter::~TextInputAdapter() {
    if (input_ != nullptr) {
        if (enabled_) {
            zwp_text_input_v3_disable(input_);
            commit_state();
        }
        zwp_text_input_v3_destroy(input_);
    }
}

Result<void> TextInputAdapter::attach(WaylandDisplay* display,
                                      WaylandSeat* seat, UpdateSink sink) {
    if (display == nullptr || seat == nullptr || sink == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "TextInputAdapter::attach: display, seat and sink are "
            "required"));
    }
    if (display->text_input_manager() == nullptr) {
        // No composing input method on this compositor: the honest
        // basic-keyboard path of the editing session stays; the adapter
        // reports unavailable.
        return {};
    }
    display_ = display;
    seat_ = seat;
    sink_ = std::move(sink);
    input_ = zwp_text_input_manager_v3_get_text_input(
        display->text_input_manager(), seat->seat());
    if (input_ == nullptr) {
        return std::unexpected(Error(
            ErrorCode::NativeFailure,
            "TextInputAdapter::attach: get_text_input failed"));
    }
    zwp_text_input_v3_add_listener(input_, &kTextInputListener, this);
    return {};
}

void TextInputAdapter::publish_state(wl_surface* surface, bool enabled,
                                     const ImeState& state) {
    if (input_ == nullptr || surface == nullptr) {
        return;
    }
    if (enabled && enabled_surface_ != nullptr &&
        enabled_surface_ != surface) {
        // The enabled target moved to another surface: the protocol
        // resets the composition state at every enable.
        zwp_text_input_v3_disable(input_);
        commit_state();
    }
    enabled_surface_ = enabled ? surface : nullptr;
    enabled_ = enabled;
    if (enabled) {
        zwp_text_input_v3_enable(input_);
        // Content type, geometry and the bounded surrounding text are
        // double-buffered; the commit below applies them.
        zwp_text_input_v3_set_content_type(
            input_, content_hints_of(state.content_hints),
            content_purpose_of(state.content_purpose));
        if (state.caret_rect_known) {
            zwp_text_input_v3_set_cursor_rectangle(
                input_,
                static_cast<std::int32_t>(state.caret_rect.origin.x),
                static_cast<std::int32_t>(state.caret_rect.origin.y),
                static_cast<std::int32_t>(state.caret_rect.size.width),
                static_cast<std::int32_t>(state.caret_rect.size.height));
        }
        if (state.surrounding.has_value()) {
            // The bounded surrounding window of the recorded editing
            // contract; a present preedit is replaced by the cursor in
            // the projection the runtime publishes.
            zwp_text_input_v3_set_surrounding_text(
                input_, state.surrounding->window.c_str(),
                static_cast<std::int32_t>(state.surrounding->cursor),
                static_cast<std::int32_t>(state.surrounding->anchor));
        }
    } else {
        zwp_text_input_v3_disable(input_);
    }
    zwp_text_input_v3_set_text_change_cause(
        input_, ZWP_TEXT_INPUT_V3_CHANGE_CAUSE_INPUT_METHOD);
    commit_state();
}

void TextInputAdapter::commit_state() {
    if (input_ == nullptr) {
        return;
    }
    zwp_text_input_v3_commit(input_);
    commit_serial_ += 1;
}

void TextInputAdapter::deliver_done() {
    if (sink_ != nullptr && enabled_surface_ != nullptr) {
        sink_(enabled_surface_, pending_update_);
    }
    // The buffered sequence is consumed; the next done starts fresh.
    pending_update_ = TextBuffer::ImeUpdate{};
    done_pending_ = false;
}

} // namespace fluido::linux_host
