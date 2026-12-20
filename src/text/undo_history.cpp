// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Undo/redo history of one TextBuffer (undo_history.hpp).

#include "undo_history.hpp"

#include <utility>

namespace fluido::text {

void UndoHistory::record(UndoEntry entry) {
    redo_.clear();
    if (!undo_.empty() && entry.coalescible && undo_.back().coalescible &&
        undo_.back().forward.size() + entry.forward.size() <=
            kMaxCoalescedEdits) {
        // Merge: the new entry's forward edits continue the run; undo
        // must reverse the new edits first, so the merged backward list
        // gets the new inverses in front.
        UndoEntry& top = undo_.back();
        top.forward.insert(top.forward.end(), entry.forward.begin(),
                           entry.forward.end());
        top.backward.insert(top.backward.begin(), entry.backward.begin(),
                            entry.backward.end());
        top.anchor_after = entry.anchor_after;
        top.caret_after = entry.caret_after;
        return;
    }
    undo_.push_back(std::move(entry));
    if (undo_.size() > kMaxEntries) {
        undo_.erase(undo_.begin()); // bounded history: oldest step drops
    }
}

UndoEntry UndoHistory::take_undo() {
    // The entry simultaneously becomes the redo candidate: a copy stays
    // on the redo stack while the caller applies the backward edits.
    redo_.push_back(undo_.back());
    UndoEntry entry = std::move(undo_.back());
    undo_.pop_back();
    return entry;
}

UndoEntry UndoHistory::take_redo() {
    undo_.push_back(redo_.back());
    UndoEntry entry = std::move(redo_.back());
    redo_.pop_back();
    return entry;
}

void UndoHistory::clear() noexcept {
    undo_.clear();
    redo_.clear();
}

} // namespace fluido::text
