// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

// Semantic model of the accessibility domain (ARCHITECTURE.txt section 6.3
// and section 5.6): the immutable projection of the committed view tree one
// surface publishes for assistive technologies. The types here are
// Fluido-owned and typed; the Linux AT-SPI translation (role numbers, state
// bit arrays, interface sets and D-Bus signatures) belongs to the platform
// adapter of a later phase and consumes these values.

// Stable identity of one semantic node: the attached view's ViewId (slot +
// generation, scoped to the surface that issued it) plus the local part
// index a compound view uses when it exposes more than one semantic node
// (ARCHITECTURE.txt section 5.6). Part 0 is the view's primary node.
struct SemanticId {
    std::uint32_t slot = 0;
    std::uint32_t generation = 0;
    std::uint32_t part = 0;

    constexpr bool is_valid() const noexcept { return slot != 0; }

    // The identity of the view this node derives from (part 0 by
    // construction; a compound part belongs to the same view).
    ViewId view() const noexcept { return ViewId{slot, generation}; }

    friend constexpr bool operator==(const SemanticId& a,
                                     const SemanticId& b) noexcept {
        return a.slot == b.slot && a.generation == b.generation &&
               a.part == b.part;
    }
    friend constexpr bool operator!=(const SemanticId& a,
                                     const SemanticId& b) noexcept {
        return !(a == b);
    }
    friend constexpr bool operator<(const SemanticId& a,
                                   const SemanticId& b) noexcept {
        if (a.slot != b.slot) {
            return a.slot < b.slot;
        }
        if (a.generation != b.generation) {
            return a.generation < b.generation;
        }
        return a.part < b.part;
    }
};

// Semantic roles of the initial toolkit scope. Roles describe meaning, not
// the concrete view class; unknown future roles stay mappable by the
// adapter instead of being forced into a wrong bucket.
enum class SemanticRole : std::uint8_t {
    Generic,    // a grouping node with no stronger meaning
    Text,       // static text content (a Label)
    Button,     // an action control
    Toggle,     // a boolean state control
    Slider,     // a bounded range control
    TextField,  // an editable text target
    Image,      // a meaningful image
    Separator,  // a structural boundary
    ScrollArea, // a scroll viewport
    Menu,       // a menu container
    MenuItem,   // one selectable command of a menu
};

// Typed state flags of a semantic node. The set is Fluido's own vocabulary;
// absence of a flag means the state does not apply.
enum class SemanticState : std::uint8_t {
    Enabled,
    Disabled,
    Focusable,
    Focused,
    Editable,
    Selected,
    Checked,
    Expanded,
    Sensitive, // value content is privacy-sensitive (password policy)
};

// A typed bit set over SemanticState.
class SemanticStateSet {
public:
    constexpr SemanticStateSet() = default;

    constexpr void set(SemanticState state) noexcept {
        bits_ |= mask(state);
    }
    constexpr void clear(SemanticState state) noexcept {
        bits_ &= ~mask(state);
    }
    constexpr bool has(SemanticState state) const noexcept {
        return (bits_ & mask(state)) != 0;
    }

    friend constexpr bool operator==(const SemanticStateSet& a,
                                     const SemanticStateSet& b) noexcept {
        return a.bits_ == b.bits_;
    }
    friend constexpr bool operator!=(const SemanticStateSet& a,
                                     const SemanticStateSet& b) noexcept {
        return !(a == b);
    }

private:
    static constexpr std::uint32_t mask(SemanticState state) noexcept {
        return 1U << static_cast<std::uint32_t>(state);
    }

    std::uint32_t bits_ = 0;
};

// Typed actions a semantic node can expose. The dispatch validates the
// requested action against the node's current snapshot and routes it to the
// live view's supported action path, never to synthetic input.
enum class SemanticActionId : std::uint8_t {
    Activate,   // activate the control (button press semantics)
    Focus,      // move focus to the node
    Increment,  // increase the value by one step
    Decrement,  // decrease the value by one step
    SetText,    // replace the whole editable text content
    InsertText, // insert text at an offset of editable content
    DeleteText, // delete a byte range of editable content
    MoveCaret,  // place the caret at an offset of editable content
};

// Numeric range information of a value-bearing node (a slider-like role).
struct SemanticRange {
    double minimum = 0.0;
    double maximum = 0.0;
    double step = 0.0;

    friend bool operator==(const SemanticRange& a,
                           const SemanticRange& b) noexcept {
        return a.minimum == b.minimum && a.maximum == b.maximum &&
               a.step == b.step;
    }
    friend bool operator!=(const SemanticRange& a,
                           const SemanticRange& b) noexcept {
        return !(a == b);
    }
};

// One node of an immutable semantic snapshot. Bounds are the presentation
// bounds in the surface's logical coordinates (the same committed geometry
// hit testing uses); the native adapter translates them into the
// coordinate space its protocol supports.
struct SemanticNode {
    SemanticId id{};
    SemanticId parent{}; // invalid id for the root node
    SemanticRole role = SemanticRole::Generic;
    std::string name;
    std::string description;
    SemanticStateSet states{};
    // Text value the node exposes (masked or empty for sensitive content).
    std::string value_text;
    // Numeric value and range when the node is value-bearing.
    std::optional<double> value;
    std::optional<SemanticRange> range;
    // The actions this node currently supports.
    std::vector<SemanticActionId> actions;
    // Presentation bounds in surface-logical coordinates; empty rect when
    // the node is not currently visible on the surface.
    Rect bounds{};

    FLUIDO_API bool operator==(const SemanticNode& other) const noexcept;
    FLUIDO_API bool operator!=(const SemanticNode& other) const noexcept;
};

struct SemanticDelta;
struct AccessibilityAction;

// The immutable semantic snapshot of one surface (ARCHITECTURE.txt
// section 6.3): nodes in deterministic pre-order (the reading order of the
// committed tree), a generation counter and the surface it belongs to. A
// snapshot is a plain immutable value; copies are cheap.
class FLUIDO_API SemanticSnapshot {
public:
    SemanticSnapshot() = default;

    // The snapshot generation; the owning surface increments it with
    // every committed semantic change.
    std::uint64_t generation() const noexcept { return generation_; }
    SurfaceId surface() const noexcept { return surface_; }
    std::uint32_t node_count() const noexcept {
        return static_cast<std::uint32_t>(nodes_.size());
    }
    const std::vector<SemanticNode>& nodes() const noexcept {
        return nodes_;
    }

    // Checked lookup by identity; null when the id is not in this
    // snapshot.
    const SemanticNode* find(SemanticId id) const noexcept;

    // The focused node identity, if a focused node exists in this
    // snapshot.
    std::optional<SemanticId> focused_id() const noexcept;

    friend bool operator==(const SemanticSnapshot& a,
                           const SemanticSnapshot& b) noexcept;
    friend bool operator!=(const SemanticSnapshot& a,
                           const SemanticSnapshot& b) noexcept;
    friend SemanticDelta compute_semantic_delta(
        const SemanticSnapshot& before, const SemanticSnapshot& after);

private:
    friend class SemanticSnapshotBuilder;

    std::uint64_t generation_ = 0;
    SurfaceId surface_{};
    std::optional<SemanticId> focused_{};
    std::vector<SemanticNode> nodes_; // pre-order, parent before children
};

// What changed between two consecutive snapshots: the identities removed,
// added or content-changed (including bounds changes), plus the focus
// transition. The native adapter consumes deltas to emit protocol events
// without diffing whole trees itself.
struct SemanticDelta {
    std::vector<SemanticId> removed;
    std::vector<SemanticId> added;
    std::vector<SemanticId> changed;
    std::optional<SemanticId> focus_from;
    std::optional<SemanticId> focus_to;

    bool empty() const noexcept {
        return removed.empty() && added.empty() && changed.empty() &&
               !focus_from.has_value() && !focus_to.has_value();
    }
};

// Diff of two snapshots by identity (content equality includes bounds).
FLUIDO_API SemanticDelta compute_semantic_delta(
    const SemanticSnapshot& before, const SemanticSnapshot& after);

// A request dispatched against the live semantic tree. The runtime checks
// the target identity against the current snapshot and the live view
// registry before the view's supported action path runs; the optional
// payloads carry meaning only for the typed actions that use them.
struct AccessibilityAction {
    SemanticId target{};
    SemanticActionId action = SemanticActionId::Activate;
    // Numeric value for value-bearing actions.
    std::optional<double> value;
    // Text payload for text actions.
    std::optional<std::string> text;
    // Byte offsets of the editable range for text actions (start
    // inclusive, end exclusive; in the target's committed text).
    std::optional<std::uint32_t> text_start;
    std::optional<std::uint32_t> text_end;
};

// Per-view accessibility overrides (ARCHITECTURE.txt section 5.4). A view
// without explicit properties participates through its default semantics
// (role-specific for the built-in views, nothing for a plain decorative
// view); explicit properties replace the default node identity, name and
// role. `decorative` excludes the view from the semantic tree while its
// children stay reachable.
struct AccessibilityProperties {
    // Role override; nullopt keeps the view's default role resolution.
    std::optional<SemanticRole> role;
    // Explicit accessible name; empty leaves the view-specific default.
    std::string name;
    // Optional longer description.
    std::string description;
    // Decorative content: excluded from the tree (DESIGN.txt section 12.2
    // - invisible decorative optical content is not an accessible node).
    bool decorative = false;
};

} // namespace fluido
