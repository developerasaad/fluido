// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private text domain header: the bounded undo/redo history of one
// TextBuffer. Entries are inverse-edit pairs; undoing applies the backward
// edits of the top entry, redoing the forward edits. Consecutive
// coalescible edits (typing runs) merge into one step. A fresh edit
// invalidates the redo stack.

#include <cstdint>
#include <vector>

#include <fluido/foundation/error.hpp>

namespace fluido::text {

// One replace operation: [start, end) -> replacement, against the text
// state it was recorded for.
struct TextEdit {
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::string replacement;
};

struct UndoEntry {
    // Applied in order on redo; forward[k] recorded against the state
    // forward[0..k-1] produced.
    std::vector<TextEdit> forward;
    // Applied in order on undo: the inverse of forward reversed.
    std::vector<TextEdit> backward;
    // Selection (anchor, caret) before the first forward edit and after
    // the last one.
    std::uint32_t anchor_before = 0;
    std::uint32_t caret_before = 0;
    std::uint32_t anchor_after = 0;
    std::uint32_t caret_after = 0;
    // Typing-run edits merge with the previous coalescible entry.
    bool coalescible = false;
};

class UndoHistory {
public:
    static constexpr std::size_t kMaxEntries = 256;
    static constexpr std::size_t kMaxCoalescedEdits = 1024;

    // Records one entry; clears the redo stack. Coalescible entries merge
    // into the previous top when it is also coalescible and the merged
    // edit count stays bounded.
    void record(UndoEntry entry);

    // Pops the top undo entry and returns it for the caller to apply its
    // backward edits; the entry simultaneously becomes the redo candidate.
    UndoEntry take_undo();
    // Pops the redo entry for the caller to apply its forward edits; the
    // entry returns to the undo stack.
    UndoEntry take_redo();

    bool can_undo() const noexcept { return !undo_.empty(); }
    bool can_redo() const noexcept { return !redo_.empty(); }
    std::size_t undo_depth() const noexcept { return undo_.size(); }
    void clear() noexcept;

private:
    std::vector<UndoEntry> undo_;
    std::vector<UndoEntry> redo_;
};

} // namespace fluido::text
