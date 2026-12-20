// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Accessibility domain implementation: the immutable semantic values and
// the snapshot diff. The AT-SPI translation stays with the later platform
// adapter; this unit owns only the typed model.

#include <fluido/accessibility/semantics.hpp>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace fluido {

bool SemanticNode::operator==(const SemanticNode& other) const noexcept {
    return id == other.id && parent == other.parent &&
           role == other.role && name == other.name &&
           description == other.description && states == other.states &&
           value_text == other.value_text && value == other.value &&
           range == other.range && actions == other.actions &&
           bounds == other.bounds;
}

bool SemanticNode::operator!=(const SemanticNode& other) const noexcept {
    return !(*this == other);
}

const SemanticNode* SemanticSnapshot::find(SemanticId id) const noexcept {
    // Pre-order nodes have no cheap positional index; the tree is small
    // (bounded by the view count) and the lookup is a linear scan. The
    // AT-SPI adapter resolves object paths against the snapshot the same
    // way.
    for (const SemanticNode& node : nodes_) {
        if (node.id == id) {
            return &node;
        }
    }
    return nullptr;
}

std::optional<SemanticId> SemanticSnapshot::focused_id() const noexcept {
    return focused_;
}

FLUIDO_API bool operator!=(const SemanticSnapshot& a,
                           const SemanticSnapshot& b) noexcept {
    return !(a == b);
}

FLUIDO_API bool operator==(const SemanticSnapshot& a,
                           const SemanticSnapshot& b) noexcept {
    // Content equality: the generation counter itself is not content; it
    // records the history of identical-looking snapshots.
    return a.surface_ == b.surface_ && a.focused_ == b.focused_ &&
           a.nodes_ == b.nodes_;
}

// Diff of two snapshots: identity-keyed membership and node equality. A
// node whose content (including bounds) changed reports under `changed`.
// A reparent with a preserved identity would also surface as `changed`
// (this phase's tree never reissues identity mid-life, so it does not
// occur).
SemanticDelta compute_semantic_delta(const SemanticSnapshot& before,
                                     const SemanticSnapshot& after) {
    SemanticDelta delta;
    // Hash quality only affects bucketing; equality resolves identity, so
    // distinct ids never merge.
    struct IdHash {
        std::size_t operator()(const SemanticId& id) const noexcept {
            const std::uint64_t combined =
                (std::uint64_t(id.slot) << 32) ^ std::uint64_t(id.generation) ^
                (std::uint64_t(id.part) << 58);
            return std::hash<std::uint64_t>{}(combined);
        }
    };
    std::unordered_map<SemanticId, const SemanticNode*, IdHash> after_nodes;
    after_nodes.reserve(after.nodes_.size());
    for (const SemanticNode& node : after.nodes_) {
        after_nodes.emplace(node.id, &node);
    }
    std::unordered_map<SemanticId, const SemanticNode*, IdHash> before_nodes;
    before_nodes.reserve(before.nodes_.size());
    for (const SemanticNode& node : before.nodes_) {
        before_nodes.emplace(node.id, &node);
        const auto placed = after_nodes.find(node.id);
        if (placed == after_nodes.end()) {
            delta.removed.push_back(node.id);
        } else if (node != *placed->second) {
            delta.changed.push_back(node.id);
        }
    }
    for (const SemanticNode& node : after.nodes_) {
        if (before_nodes.find(node.id) == before_nodes.end()) {
            delta.added.push_back(node.id);
        }
    }
    delta.focus_from = before.focused_;
    delta.focus_to = after.focused_;
    return delta;
}

} // namespace fluido
