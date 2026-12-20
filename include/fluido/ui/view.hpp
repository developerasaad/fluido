// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <memory>

#include <fluido/accessibility/semantics.hpp>
#include <fluido/appearance/appearance.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/foundation/transform.hpp>
#include <fluido/input/event.hpp>
#include <fluido/text/text_system.hpp>
#include <fluido/ui/event_context.hpp>
#include <fluido/ui/layout.hpp>

#include <optional>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

class AccessibilityBuilder;
class EventContext;
class InputRouter;
class Painter;
class TextBuffer;
class ViewSceneBuilder;
class ViewTree;

// Visibility modes of a view (ARCHITECTURE.txt section 4.1): hidden takes
// no layout space; reserved keeps its slot but is neither painted nor
// hit-testable.
enum class Visibility : std::uint8_t {
    Visible,
    Hidden,
    Reserved,
};

// Effective enabled state resolved down the hierarchy.
enum class InteractionState : std::uint8_t {
    Enabled,
    Disabled,
};

// The paint context handed to View::paint: the immutable resolved
// appearance of the surface generation, the view's local bounds, the
// device scale and the text service for text recording. No mutation, no
// GPU access, no host handles.
class PaintContext {
public:
    PaintContext() = default;
    PaintContext(const AppearanceSnapshot& appearance, const Rect& bounds,
                 float scale, TextSystem* text) noexcept
        : appearance_(&appearance),
          bounds_(bounds),
          scale_(scale),
          text_(text) {}

    const AppearanceSnapshot& appearance() const noexcept {
        static const AppearanceSnapshot kDefault =
            AppearanceSnapshot::resolve(AppearancePreferences{}, 1);
        return appearance_ != nullptr ? *appearance_ : kDefault;
    }
    const Rect& bounds() const noexcept { return bounds_; }
    float scale() const noexcept { return scale_; }
    TextSystem* text_system() const noexcept { return text_; }

private:
    const AppearanceSnapshot* appearance_ = nullptr;
    Rect bounds_{};
    float scale_ = 1.0F;
    TextSystem* text_ = nullptr;
};

// The persistent view contract (ARCHITECTURE.txt section 4.1). A View is
// constructed unattached; the surface's view tree assigns its identity at
// attachment. Model state (bounds, visibility, enabled, transform,
// opacity, content) is authoritative; presentation values derived from
// animation are read at frame time.
class FLUIDO_API View {
public:
    FLUIDO_API virtual ~View();

    View(const View&) = delete;
    View& operator=(const View&) = delete;

    // Identity: valid only while attached to a surface's tree.
    FLUIDO_API ViewId id() const noexcept;
    // Borrowed parent link; null until attached and after detach.
    FLUIDO_API View* parent() const noexcept;
    // Final arranged bounds in the parent's coordinate space.
    FLUIDO_API Rect bounds() const noexcept;
    // The view's surface; null while unattached.
    FLUIDO_API SurfaceId surface_id() const noexcept;

    // --- Model state ---------------------------------------------------------
    FLUIDO_API void set_layout(LayoutProperties properties);
    FLUIDO_API void set_enabled(bool enabled);
    FLUIDO_API void set_visibility(Visibility visibility);
    FLUIDO_API void set_transform(Transform transform);
    FLUIDO_API void set_opacity(float opacity);
    FLUIDO_API void set_accessibility(AccessibilityProperties properties);

    LayoutProperties layout_properties() const noexcept {
        return layout_properties_;
    }
    Visibility visibility() const noexcept { return visibility_; }
    bool enabled() const noexcept { return enabled_; }
    Transform transform() const noexcept { return transform_; }
    float opacity() const noexcept { return opacity_; }
    // The explicit accessibility overrides (ARCHITECTURE.txt section 5.4).
    const AccessibilityProperties& accessibility() const noexcept {
        return accessibility_;
    }
    // Effective enabled state including ancestors.
    FLUIDO_API InteractionState interaction_state() const noexcept;
    bool is_effectively_visible() const noexcept;
    // True while the view belongs to an attached tree (identity valid).
    bool is_attached() const noexcept { return tree_ != nullptr; }

    // The baseline of the view's content along its local y axis (the
    // text ascent for labels; the bottom for plain content), used by
    // baseline-aligned stacks.
    FLUIDO_API virtual float content_baseline() const noexcept;

    // --- Editing model -------------------------------------------------------
    // The editing target's model (null on plain views). A view that owns
    // an editable TextBuffer overrides this; the runtime's editing
    // session binds the focused target's buffer through it.
    virtual TextBuffer* editing_model() noexcept;

    // The caret rectangle in this view's local coordinates while it is
    // the focused editing target (nullopt when the caret position is
    // unknown). The editing session maps it through the committed
    // presentation into surface coordinates for the IME host contract.
    virtual std::optional<Rect> editing_caret_rect() const noexcept;

protected:
    View();

    // --- Layout contract ------------------------------------------------------
    // Measures the view's intrinsic content under the constraints and
    // returns the finite desired size. Must not mutate externally visible
    // state.
    virtual Size measure(const Constraints& constraints,
                         const LayoutContext& context) = 0;
    // Assigns the final bounds; a view may re-measure its content for the
    // given width here (width-dependent text height).
    virtual void arrange(const Rect& rect, const LayoutContext& context);
    // Pure recording of the view's local drawing (local space: the
    // top-left of `bounds`).
    virtual void paint(Painter& painter, const PaintContext& context) const = 0;

    // --- Event contract ------------------------------------------------------
    virtual EventResult on_event(const InputEvent& event, EventContext& context);

    // --- Editing model -------------------------------------------------------
    // (public editing queries above)

    // --- Accessibility --------------------------------------------------------
    // Routes one checked semantic action against this view's live state;
    // returns true when the view performed it. The default implementation
    // performs nothing (an unsupported action is honestly unperformed).
    virtual bool on_accessibility_action(const AccessibilityAction& action);

    // --- Lifecycle hooks ------------------------------------------------------
    virtual void on_attach();
    virtual void on_detach();

    // --- Semantics collection ------------------------------------------------
    // Collects this view's semantic nodes into the builder (role, name,
    // states, value and actions; the builder derives identity, parent,
    // focus/disabled states and presentation bounds from the tree). The
    // default implementation contributes one node from the stored
    // accessibility properties and nothing for a plain decorative view.
    virtual void describe_accessibility(AccessibilityBuilder& builder) const;

    // --- Invalidation (ARCHITECTURE.txt section 4.3) -----------------------
    // Invalidates layout (the subtree re-measures/re-arranges at the next
    // frame), paint (local drawing), or both. Layout invalidation implies
    // paint invalidation of the affected coverage. Semantics-only
    // invalidation publishes a semantic update without a render when the
    // visual state is unchanged (ARCHITECTURE.txt section 4.3).
    FLUIDO_API void invalidate_layout();
    FLUIDO_API void invalidate_paint();
    FLUIDO_API void invalidate_accessibility();

    friend class Container;
    friend class EditingSession; // the focused target's invalidations
    friend class InputRouter;
    friend class LayoutContext;
    friend class SemanticSnapshotBuilder;
    friend class Surface; // the runtime dispatches checked semantic actions
    friend class ViewSceneBuilder;
    friend class ViewTree;
private:
    // Tree-managed internal state: identity, parent link, dirty flags.
    ViewId id_{};
    SurfaceId surface_{};
    View* parent_ = nullptr;
    ViewTree* tree_ = nullptr;
    bool layout_dirty_ = true;
    bool paint_dirty_ = true;
    bool removal_pending_ = false;

    LayoutProperties layout_properties_{};
    Visibility visibility_ = Visibility::Visible;
    bool enabled_ = true;
    Transform transform_{};
    float opacity_ = 1.0F;
    Rect bounds_{};
    AccessibilityProperties accessibility_{};
};

} // namespace fluido
