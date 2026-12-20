// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private ui domain header: the semantic snapshot builder
// (ARCHITECTURE.txt sections 6.3 and 5.6). Walks the committed view tree
// in reading order, composes the presentation placement transforms,
// collects each view's semantic drafts through View::describe_accessibility
// and produces the immutable SemanticSnapshot plus the delta against the
// previously committed snapshot.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <fluido/accessibility/semantics.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/foundation/transform.hpp>

// Export control for the designated seam (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

class View;
class ViewTree;

// The draft of one semantic node a view describes itself with. The builder
// derives identity (the view's slot/generation plus the part), the parent
// (the nearest ancestor that contributed nodes), the Enabled/Disabled,
// Focusable and Focused states and the presentation bounds; everything in
// the draft is the view's own semantic content.
struct SemanticDraft {
    std::uint32_t part = 0; // compound-part index; 0 is the primary node
    SemanticRole role = SemanticRole::Generic;
    std::string name;
    std::string description;
    SemanticStateSet states;
    std::string value_text;
    std::optional<double> value;
    std::optional<SemanticRange> range;
    std::vector<SemanticActionId> actions;
};

// The collection surface handed to View::describe_accessibility. It
// registers no transport and mutates nothing; nodes land in the caller's
// draft list.
class AccessibilityBuilder {
public:
    explicit AccessibilityBuilder(std::vector<SemanticDraft>& drafts) noexcept
        : drafts_(&drafts) {}

    void add_node(SemanticDraft draft) { drafts_->push_back(std::move(draft)); }

private:
    std::vector<SemanticDraft>* drafts_;
};

class SemanticSnapshotBuilder {
public:
    struct Inputs {
        ViewTree& tree;
        SurfaceId surface{};
        std::uint64_t generation = 0;
        ViewId focused{};
    };

    // Builds the snapshot of the committed tree. Views hidden or reserved
    // (including their subtrees) do not appear; a not-effectively-visible
    // subtree does not either.
    FLUIDO_API static SemanticSnapshot build(const Inputs& inputs);

private:
    static void collect_view(View& view, const ViewTree& tree,
                             const Transform& surface_from_parent,
                             const SemanticId& parent,
                             ViewId focused,
                             std::vector<SemanticNode>& nodes);
};

} // namespace fluido
