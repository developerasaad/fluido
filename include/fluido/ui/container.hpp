// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <memory>
#include <utility>

#include <fluido/foundation/error.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/ui/view.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

class InputRouter;
class ViewSceneBuilder;
template <class Visit>
void walk_views(View& view, const Visit& visit);

// The owning container (ARCHITECTURE.txt section 5.4). Children are owned
// through unique ownership; the parent link and identities are managed by
// the surface's view tree. Construction of unattached children is
// synchronous; mutations of an attached tree requested during dispatch or
// traversal are deferred to the safe boundary.
class FLUIDO_API Container : public View {
public:
    // A plain grouping container is constructible directly; the layout
    // views (Stack, Overlay, Panel) derive from it.
    FLUIDO_API Container();

    // Adds an owned child. The child must not be attached (use the
    // ownership-transfer path, take(), for reparenting). An attached
    // container defers the insertion when a dispatch/traversal is active;
    // the child's identity is issued when it attaches.
    FLUIDO_API Result<void> add(std::unique_ptr<View> child);

    // Constructs and adds in one step; the returned reference is valid
    // until the child is removed or the container destroyed.
    template <class T, class... Args>
    T& emplace(Args&&... args) {
        std::unique_ptr<T> node = std::make_unique<T>(std::forward<Args>(args)...);
        T& added = *node;
        (void)add(std::move(node));
        return added;
    }

    // Removes a child and returns the ownership. The identity becomes
    // unavailable immediately, even though the tree mutation itself may
    // be deferred until the safe boundary.
    FLUIDO_API Result<std::unique_ptr<View>> take(ViewId child);

    // Removes and destroys a child. The identity becomes unavailable
    // immediately.
    FLUIDO_API Result<void> remove(ViewId child);

protected:
    // Base container layout: children measure under the full constraints
    // and arrange onto the full content area (a plain grouping node).
    FLUIDO_API Size measure(const Constraints& constraints,
                            const LayoutContext& context) override;
    FLUIDO_API void arrange(const Rect& rect,
                            const LayoutContext& context) override;
    FLUIDO_API void paint(Painter& painter,
                          const PaintContext& context) const override;

    // The owned children in insertion order; layout subclasses read this
    // through the protected access (the public API never exposes it).
    FLUIDO_API const std::vector<std::unique_ptr<View>>& children() const noexcept;

    // Defers the mutation through the tree when a dispatch/traversal is
    // active; plain state when unattached.
    void note_child_changes();

private:
    friend class ViewTree;
    friend class InputRouter;
    friend class ViewSceneBuilder;
    friend class SemanticSnapshotBuilder;
    template <class Visit>
    friend void walk_views(View& view, const Visit& visit);
    std::vector<std::unique_ptr<View>> children_;

    virtual void on_child_added(View& child);
    virtual void on_child_removed(View& child);
};

} // namespace fluido
