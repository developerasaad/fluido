// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// The focused editing session (editing_session.hpp).

#include "editing_session.hpp"

#include <array>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

#include <fluido/runtime/runtime.hpp>
#include <fluido/ui/view.hpp>

namespace fluido {

namespace {

// Encodes one code point as UTF-8 (the keyboard fallback's text path).
std::array<char, 5> encode_utf8(std::uint32_t codepoint) {
    std::array<char, 5> out{'\0', '\0', '\0', '\0', '\0'};
    if (codepoint <= 0x7FU) {
        out[0] = static_cast<char>(codepoint);
    } else if (codepoint <= 0x7FFU) {
        out[0] = static_cast<char>(0xC0U | (codepoint >> 6U));
        out[1] = static_cast<char>(0x80U | (codepoint & 0x3FU));
    } else if (codepoint <= 0xFFFFU) {
        out[0] = static_cast<char>(0xE0U | (codepoint >> 12U));
        out[1] = static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU));
        out[2] = static_cast<char>(0x80U | (codepoint & 0x3FU));
    } else {
        out[0] = static_cast<char>(0xF0U | (codepoint >> 18U));
        out[1] = static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3FU));
        out[2] = static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU));
        out[3] = static_cast<char>(0x80U | (codepoint & 0x3FU));
    }
    return out;
}

// The composed surface transform of one view: the product of the
// placements along its ancestor chain (the same presentation geometry hit
// testing uses).
Transform surface_transform(const ViewTree& tree, const View& view) {
    std::vector<const View*> chain;
    for (const View* node = &view; node != nullptr; node = node->parent()) {
        chain.push_back(node);
    }
    Transform total{};
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        total = total * tree.presentation_placement(**it);
    }
    return total;
}

// A printable key: a code point of the host keymap, excluding control
// characters (C0 range) and delete.
bool printable_key(const InputEvent& event) {
    return event.logical_key >= 0x20U && event.logical_key != 0x7FU;
}

} // namespace

void EditingSession::set_context(ViewTree& tree, FocusScope& focus,
                                 Runtime& runtime, SurfaceId surface) {
    tree_ = &tree;
    focus_ = &focus;
    runtime_ = &runtime;
    surface_ = surface;
}

TextBuffer* EditingSession::live_buffer() {
    View* view = live_target();
    return view != nullptr ? view->editing_model() : nullptr;
}

View* EditingSession::live_target() {
    if (!target_.is_valid() || tree_ == nullptr) {
        return nullptr;
    }
    // A stale target resolves to null here; the binding is released by
    // sync()/deactivate(), never from this lookup (release_binding
    // itself resolves the live buffer, so recursing here would not
    // terminate when the target view is already destroyed).
    return tree_->find(target_);
}

HostServices* EditingSession::host() {
    if (runtime_ == nullptr) {
        return nullptr;
    }
    return detail::HostServiceLink::services_of(*runtime_);
}

void EditingSession::release_binding() {
    if (!target_.is_valid()) {
        return;
    }
    // A focused target losing the session cancels its composition
    // (ARCHITECTURE.txt section 3: focus loss cancels composition).
    if (TextBuffer* buffer = live_buffer()) {
        buffer->cancel_composition();
    }
    target_ = ViewId{};
    epoch_ += 1;
    pending_read_epoch_ = 0;
    publish_ime_state(false, nullptr, nullptr);
    published_revision_ = 0;
    // Unregister the completion sink; its pending transfers cancel.
    if (HostServices* services = host()) {
        services->set_sink(nullptr);
        services->cancel_pending();
    }
}

void EditingSession::deactivate() { release_binding(); }

void EditingSession::sync() {
    if (tree_ == nullptr || focus_ == nullptr) {
        return;
    }
    const ViewId focused = focus_->focused_id();
    View* view = focused.is_valid() ? tree_->find(focused) : nullptr;
    TextBuffer* model = view != nullptr ? view->editing_model() : nullptr;
    if (model == nullptr) {
        if (target_.is_valid()) {
            release_binding();
        }
        return;
    }
    if (target_ != focused) {
        release_binding();
        target_ = focused;
        epoch_ += 1;
        published_revision_ = 0;
        // The session becomes the completion sink of its host while
        // bound.
        if (HostServices* services = host()) {
            services->set_sink(this);
        }
    }
    if (published_revision_ != model->state_revision() || !ime_enabled_) {
        publish_ime_state(true, model, view);
    }
}

void EditingSession::publish_ime_state(bool enabled, TextBuffer* buffer,
                                       View* target) {
    HostServices* services = host();
    if (services == nullptr) {
        return;
    }
    ImeState state;
    state.enabled = enabled;
    if (enabled && buffer != nullptr && target != nullptr) {
        state.content_purpose = buffer->content_purpose();
        state.content_hints = buffer->content_hints();
        state.surrounding = buffer->surrounding_text();
        if (const std::optional<Rect> caret = target->editing_caret_rect();
            caret.has_value()) {
            // The view reports the caret rect in its own local space; the
            // session maps it through the committed presentation into
            // surface coordinates (ARCHITECTURE.txt section 6.2).
            const Transform transform = surface_transform(*tree_, *target);
            const Point a = transform.map(caret->origin);
            const Point b = transform.map(
                Point{caret->origin.x + caret->size.width,
                      caret->origin.y + caret->size.height});
            const float left = std::min(a.x, b.x);
            const float top = std::min(a.y, b.y);
            state.caret_rect = Rect{
                Point{left, top},
                Size{std::abs(a.x - b.x), std::abs(a.y - b.y)}};
            state.caret_rect_known = true;
        }
        published_revision_ = buffer->state_revision();
    } else {
        published_revision_ = 0;
    }
    ime_enabled_ = enabled;
    services->publish_ime_state(surface_, state);
}

void EditingSession::after_buffer_change(TextBuffer& buffer) {
    if (View* view = live_target()) {
        // Text, caret and selection changes relayout the target view and
        // update its semantics.
        view->invalidate_layout();
        view->invalidate_paint();
        view->invalidate_accessibility();
        publish_ime_state(true, &buffer, view);
    }
}

bool EditingSession::try_key_event(const InputEvent& event) {
    if (event.kind != InputEvent::Kind::KeyDown &&
        event.kind != InputEvent::Kind::KeyRepeat) {
        return false;
    }
    TextBuffer* buffer = live_buffer();
    if (buffer == nullptr) {
        return false;
    }
    const bool control = event.modifiers.control;
    const PhysicalKey physical = event.physical_key;

    // Composition is active: plain keyboard typing breaks it (the
    // preedit is removed when the user types with the keyboard, the
    // text-input contract's change cause).
    if (buffer->has_composition() && !control) {
        if (printable_key(event) ||
            physical == PhysicalKey::Backspace ||
            physical == PhysicalKey::Delete ||
            physical == PhysicalKey::Escape) {
            buffer->cancel_composition();
        } else {
            return false; // navigation during composition is the IME's
        }
    }

    // Clipboard/undo commands (control + letter).
    if (control && !event.modifiers.alt && !event.modifiers.meta &&
        event.logical_key != 0) {
        const char letter = static_cast<char>(
            (event.logical_key >= 'A' && event.logical_key <= 'Z')
                ? event.logical_key + 0x20U
                : event.logical_key);
        switch (letter) {
        case 'c':
            // Sensitive content is never written to a clipboard.
            if (!buffer->is_sensitive() &&
                buffer->selection_start() != buffer->selection_end()) {
                if (HostServices* services = host()) {
                    ClipboardWrite write;
                    write.text_utf8 = buffer->text().substr(
                        buffer->selection_start(),
                        buffer->selection_end() - buffer->selection_start());
                    (void)services->request_clipboard_write(write);
                }
            }
            return true;
        case 'x':
            if (!buffer->is_sensitive() &&
                buffer->selection_start() != buffer->selection_end()) {
                if (HostServices* services = host()) {
                    ClipboardWrite write;
                    write.text_utf8 = buffer->text().substr(
                        buffer->selection_start(),
                        buffer->selection_end() - buffer->selection_start());
                    (void)services->request_clipboard_write(write);
                }
                (void)buffer->delete_range(buffer->selection_start(),
                                           buffer->selection_end());
                after_buffer_change(*buffer);
            }
            return true;
        case 'v': {
            // The asynchronous read: the completion carries this epoch;
            // a stale completion is rejected.
            HostServices* services = host();
            if (services == nullptr || !services->has_clipboard()) {
                return true; // no clipboard in this host: nothing to paste
            }
            ClipboardRead read;
            pending_read_epoch_ = epoch_ * 1000U + buffer->state_revision();
            read.request_epoch = pending_read_epoch_;
            const Result<void> requested =
                services->request_clipboard_read(read);
            if (!requested.has_value()) {
                pending_read_epoch_ = 0;
            }
            return true;
        }
        case 'z':
            if (buffer->can_undo()) {
                (void)buffer->undo();
                after_buffer_change(*buffer);
            }
            return true;
        case 'y':
            if (buffer->can_redo()) {
                (void)buffer->redo();
                after_buffer_change(*buffer);
            }
            return true;
        case 'a':
            (void)buffer->select_all();
            after_buffer_change(*buffer);
            return true;
        default:
            return false;
        }
    }

    // Navigation and deletion keys.
    const bool shift = event.modifiers.shift;
    switch (physical) {
    case PhysicalKey::Left:
    case PhysicalKey::Right: {
        if (control) {
            // Word navigation.
            if (buffer->selection_start() == buffer->selection_end()) {
                const std::uint32_t moved =
                    physical == PhysicalKey::Left
                        ? buffer->previous_word(buffer->caret())
                        : buffer->next_word(buffer->caret());
                (void)buffer->set_selection(
                    shift ? buffer->anchor() : moved, moved);
            } else if (!shift) {
                // Collapse and step from the near edge.
                const std::uint32_t edge =
                    physical == PhysicalKey::Left
                        ? buffer->previous_word(buffer->selection_start())
                        : buffer->next_word(buffer->selection_end());
                (void)buffer->set_selection(edge, edge);
            } else {
                const std::uint32_t moved =
                    physical == PhysicalKey::Left
                        ? buffer->previous_word(buffer->caret())
                        : buffer->next_word(buffer->caret());
                (void)buffer->set_selection(buffer->anchor(), moved);
            }
            break;
        }
        if (buffer->selection_start() != buffer->selection_end() && !shift) {
            // Collapse to the edge a plain arrow leaves from.
            const std::uint32_t edge =
                physical == PhysicalKey::Left
                    ? buffer->selection_start()
                    : buffer->selection_end();
            (void)buffer->set_selection(edge, edge);
            break;
        }
        const std::uint32_t moved =
            physical == PhysicalKey::Left
                ? buffer->previous_grapheme(buffer->caret())
                : buffer->next_grapheme(buffer->caret());
        (void)buffer->set_selection(shift ? buffer->anchor() : moved,
                                    moved);
        break;
    }
    case PhysicalKey::Home:
    case PhysicalKey::End: {
        const std::uint32_t edge = physical == PhysicalKey::Home
                                       ? 0
                                       : buffer->length();
        (void)buffer->set_selection(shift ? buffer->anchor() : edge,
                                    edge);
        break;
    }
    case PhysicalKey::Backspace:
        if (control) {
            (void)buffer->delete_word_backward();
        } else {
            (void)buffer->delete_backward();
        }
        after_buffer_change(*buffer);
        return true;
    case PhysicalKey::Delete:
        if (control) {
            (void)buffer->delete_word_forward();
        } else {
            (void)buffer->delete_forward();
        }
        after_buffer_change(*buffer);
        return true;
    default:
        break;
    }

    // Caret movement without a content change: selection edits still
    // publish state (the surrounding text follows the caret).
    if (physical == PhysicalKey::Left || physical == PhysicalKey::Right ||
        physical == PhysicalKey::Home || physical == PhysicalKey::End) {
        if (View* view = live_target()) {
            view->invalidate_accessibility(); // selection state is semantic
        }
        publish_ime_state(true, buffer, live_target());
        return true;
    }

    // The committed text of a completed host compose sequence (the
    // platform keymap's dead keys): the whole payload inserts at the
    // caret, bypassing the single-code-point path.
    if (!event.committed_text.empty() && !control) {
        (void)buffer->insert_at_caret(event.committed_text);
        after_buffer_change(*buffer);
        return true;
    }

    // Plain printable text: the basic keyboard input path (no IME host
    // or a host without composition). Inserted as one grapheme per
    // keystroke; single-line policy and validation live in the buffer.
    if (printable_key(event) && !event.modifiers.alt &&
        !event.modifiers.meta) {
        const std::array<char, 5> encoded = encode_utf8(event.logical_key);
        const std::size_t length = std::strlen(encoded.data());
        (void)buffer->insert_at_caret(
            std::string_view(encoded.data(), length));
        after_buffer_change(*buffer);
        return true;
    }
    return false;
}

void EditingSession::apply_ime_update(const TextBuffer::ImeUpdate& update) {
    TextBuffer* buffer = live_buffer();
    if (buffer == nullptr) {
        return; // no focused editable target: the update is not applicable
    }
    const Result<void> applied = buffer->apply_ime_update(update);
    if (applied.has_value()) {
        after_buffer_change(*buffer);
    }
}

void EditingSession::complete_clipboard_read(
    std::uint64_t request_epoch, Result<ClipboardPayload> payload) {
    // Stale completions are rejected by identity/epoch: the request the
    // host completed must still be this session's outstanding request.
    if (request_epoch != pending_read_epoch_ || !payload.has_value()) {
        pending_read_epoch_ = 0;
        return;
    }
    pending_read_epoch_ = 0;
    TextBuffer* buffer = live_buffer();
    if (buffer == nullptr) {
        return; // the target went away while the transfer was pending
    }
    if (payload->mime_type.rfind("text/plain", 0) == 0 &&
        !payload->data.empty()) {
        (void)buffer->insert_at_caret(payload->data);
        after_buffer_change(*buffer);
    }
}

void EditingSession::deliver_drop(const DragDrop& drop) {
    // The same bounded-text policy as a completed clipboard read: the
    // external payload inserts at the caret of the focused editable
    // target (the release position is recorded by the host; the caret is
    // the editing insertion point).
    TextBuffer* buffer = live_buffer();
    if (buffer == nullptr) {
        return; // no focused editable target: the drop is not applicable
    }
    bool text_payload = false;
    for (const std::string& mime : drop.mime_types) {
        if (mime.rfind("text/plain", 0) == 0) {
            text_payload = true;
            break;
        }
    }
    if (text_payload && !drop.text_utf8.empty()) {
        (void)buffer->insert_at_caret(drop.text_utf8);
        after_buffer_change(*buffer);
    }
}

} // namespace fluido
