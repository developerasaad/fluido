// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private graphics domain header: the ordered immutable command list a
// Painter records. Commands are plain values (no live view or callback
// references); value equality of the whole sequence drives the scene
// damage diff, and the renderer resolves the recorded local-space data
// against the accumulated scopes at execution time.

#include <cstdint>
#include <vector>

#include <fluido/foundation/color.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/foundation/transform.hpp>

#include <fluido/graphics/image.hpp>
#include <fluido/graphics/material.hpp>
#include <fluido/graphics/path.hpp>
#include <fluido/graphics/shape.hpp>
#include <fluido/text/text_layout.hpp>

// Export control for the designated test seam (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

class DisplayList {
public:
    enum class Kind {
        // Ordered scope changes; each Push pairs with the next Pop at the
        // same scope depth.
        PushClip,
        PopClip,
        PushTransform,
        PopTransform,
        PushOpacity,
        PopOpacity,
        BeginGroup,
        EndGroup,
        // Explicit material group: related optical shapes of one logical
        // functional cluster that may merge within the bounded merge
        // distance (DESIGN.txt 7.5).
        PushMaterialGroup,
        PopMaterialGroup,
        // Ordered draws.
        Draw,
    };

    // Local-space description of one draw. Only the members of the
    // active kind carry meaning; the rest are default values so whole
    // commands stay value-comparable for the damage diff.
    struct Draw {
        enum class Form {
            Shape,      // shape + material (covers fill_rect/rounded/ellipse
                        // and draw_material of a solid)
            PathFill,   // path + color, path's own fill rule
            PathStroke, // path + stroke style + color
            Image,      // image handle + destination rect
            Text,       // immutable TextLayout + position + color
        };
        Form form = Form::Shape;
        Shape shape{};
        Material material{};
        Path path{};
        StrokeStyle stroke{};
        Color color{};
        ImageId image{};
        PixelSize image_size{};
        Rect destination{};
        // Form::Text: the immutable layout drawn at the position.
        TextLayout layout{};
        Point position{};

        friend bool operator==(const Draw& a, const Draw& b) noexcept {
            return a.form == b.form && a.shape == b.shape &&
                   a.material == b.material && a.path == b.path &&
                   a.stroke == b.stroke && a.color == b.color &&
                   a.image == b.image && a.image_size == b.image_size &&
                   a.destination == b.destination && a.layout == b.layout &&
                   a.position == b.position;
        }
        friend bool operator!=(const Draw& a, const Draw& b) noexcept {
            return !(a == b);
        }
    };

    struct Command {
        Kind kind = Kind::Draw;
        Draw draw{};                // Kind::Draw
        Rect clip{};                // Kind::PushClip (local space)
        Transform transform{};      // Kind::PushTransform (composed onto the
                                    // accumulated transform)
        float opacity = 1.0F;      // Kind::PushOpacity (multiplied later)
        float group_opacity = 1.0F; // Kind::BeginGroup
        MaterialGroupId material_group{}; // Kind::PushMaterialGroup
        float merge_distance = 0.0F; // Kind::PushMaterialGroup (LU)

        friend bool operator==(const Command& a, const Command& b) noexcept {
            return a.kind == b.kind && a.draw == b.draw && a.clip == b.clip &&
                   a.transform == b.transform && a.opacity == b.opacity &&
                   a.group_opacity == b.group_opacity &&
                   a.material_group == b.material_group &&
                   a.merge_distance == b.merge_distance;
        }
        friend bool operator!=(const Command& a, const Command& b) noexcept {
            return !(a == b);
        }
    };

    DisplayList() = default;

    void reserve_more(std::size_t count);
    void push(const Command& command);
    bool pop_if_push_matches(Kind push_kind);

    const std::vector<Command>& commands() const noexcept { return commands_; }
    FLUIDO_API bool is_balanced() const noexcept;
    bool is_failed() const noexcept { return failed_; }
    void mark_failed() noexcept { failed_ = true; }

    // Conservative local-space bounds of one command's visual footprint,
    // including the stroke width padding of stroked paths. Returns an empty
    // rect for scope-only commands and degenerate draws.
    FLUIDO_API Rect command_bounds(const Command& command) const;

    friend bool operator==(const DisplayList& a, const DisplayList& b) noexcept {
        return a.commands_ == b.commands_;
    }
    friend bool operator!=(const DisplayList& a, const DisplayList& b) noexcept {
        return !(a == b);
    }

private:
    std::vector<Command> commands_;
    bool failed_ = false;
};

} // namespace fluido
