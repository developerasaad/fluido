// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "render_plan.hpp"

#include <algorithm>

namespace fluido {

namespace {

Rect transform_bounds(const Rect& rect, const Transform& transform) {
    if (rect.is_empty()) {
        return Rect{};
    }
    const Point corners[4] = {
        transform.map(Point{rect.left(), rect.top()}),
        transform.map(Point{rect.right(), rect.top()}),
        transform.map(Point{rect.right(), rect.bottom()}),
        transform.map(Point{rect.left(), rect.bottom()}),
    };
    float x0 = corners[0].x;
    float y0 = corners[0].y;
    float x1 = corners[0].x;
    float y1 = corners[0].y;
    for (const Point& corner : corners) {
        x0 = std::min(x0, corner.x);
        y0 = std::min(y0, corner.y);
        x1 = std::max(x1, corner.x);
        y1 = std::max(y1, corner.y);
    }
    return Rect{Point{x0, y0}, Size{x1 - x0, y1 - y0}};
}

// Diagonal (axis-preserving) transforms keep target-space clips exact
// axis-aligned rectangles; anything else cannot be enforced with a scissor.
bool transform_is_axis_aligned(const Transform& transform) noexcept {
    return transform.m12() == 0.0F && transform.m21() == 0.0F;
}

struct PlanBuilder {
    const RenderFrame& frame;
    RenderPlan plan;
    std::string failure;

    // The logical-to-buffer mapping: recorded scopes compose on top of
    // the frame scale, so every resolved bound below is in target pixels.
    Transform transform{Transform::scaling(frame.scale().value,
                                           frame.scale().value)};
    std::vector<Transform> transform_stack;
    float opacity = 1.0F;
    std::vector<float> opacity_stack;
    Rect clip{}; // target-space; full extent when no clip is open
    std::vector<Rect> clip_stack;
    // Group bounds accumulation: one entry per open group.
    std::vector<Rect> group_bounds;
    std::vector<std::size_t> group_entry_index;
    // Open material group scopes: entry index into plan.material_groups.
    std::vector<int> open_material_groups;

    // Whether one draw routes through the material pass: frost, glass or
    // a solid that carries an elevation shadow.
    static bool is_material_draw(const DisplayList::Draw& draw) noexcept {
        const Material& material = draw.material;
        return draw.form == DisplayList::Draw::Form::Shape &&
               (material.is_frost() || material.is_glass() ||
                (material.is_solid() &&
                 material.solid().shadow.max_alpha > 0.0F));
    }

    explicit PlanBuilder(const RenderFrame& frame_in)
        : frame(frame_in),
          clip(Point{0.0F, 0.0F},
               Size{float(frame_in.pixel_size().width),
                    float(frame_in.pixel_size().height)}) {}

    void push_entry(const PlanEntry& entry) {
        plan.entries.push_back(entry);
    }

    void walk() {
        const DisplayList& list = frame.display_list();
        for (const DisplayList::Command& command : list.commands()) {
            switch (command.kind) {
            case DisplayList::Kind::PushClip: {
                if (!transform_is_axis_aligned(transform)) {
                    failure = "clip pushed under a non-axis-aligned "
                              "transform cannot be enforced in this phase";
                    return;
                }
                const Rect target_clip =
                    transform_bounds(command.clip, transform);
                clip_stack.push_back(clip);
                clip = target_clip.intersection(clip);
                break;
            }
            case DisplayList::Kind::PopClip: {
                if (!clip_stack.empty()) {
                    clip = clip_stack.back();
                    clip_stack.pop_back();
                }
                break;
            }
            case DisplayList::Kind::PushTransform: {
                transform_stack.push_back(transform);
                transform = transform * command.transform;
                break;
            }
            case DisplayList::Kind::PopTransform: {
                if (!transform_stack.empty()) {
                    transform = transform_stack.back();
                    transform_stack.pop_back();
                }
                break;
            }
            case DisplayList::Kind::PushOpacity: {
                opacity_stack.push_back(opacity);
                opacity *= command.opacity;
                break;
            }
            case DisplayList::Kind::PopOpacity: {
                if (!opacity_stack.empty()) {
                    opacity = opacity_stack.back();
                    opacity_stack.pop_back();
                }
                break;
            }
            case DisplayList::Kind::BeginGroup: {
                PlanEntry entry;
                entry.kind = PlanEntry::Kind::GroupBegin;
                entry.group_opacity = command.group_opacity;
                entry.group_bounds = Rect{};
                group_bounds.push_back(Rect{});
                group_entry_index.push_back(plan.entries.size());
                push_entry(entry);
                break;
            }
            case DisplayList::Kind::EndGroup: {
                PlanEntry entry;
                entry.kind = PlanEntry::Kind::GroupEnd;
                if (!group_bounds.empty()) {
                    entry.group_bounds = group_bounds.back();
                    group_bounds.pop_back();
                    // The matching GroupBegin entry keeps the bounds and the
                    // opacity for the composite step.
                    if (!group_entry_index.empty()) {
                        plan.entries[group_entry_index.back()].group_bounds =
                            entry.group_bounds;
                        entry.group_opacity =
                            plan.entries[group_entry_index.back()].group_opacity;
                        group_entry_index.pop_back();
                    }
                }
                push_entry(entry);
                break;
            }
            case DisplayList::Kind::PushMaterialGroup: {
                MaterialGroupPlan group;
                group.id = command.material_group;
                group.merge_distance = command.merge_distance;
                plan.material_groups.push_back(group);
                open_material_groups.push_back(
                    int(plan.material_groups.size()) - 1);
                break;
            }
            case DisplayList::Kind::PopMaterialGroup: {
                if (!open_material_groups.empty()) {
                    open_material_groups.pop_back();
                }
                break;
            }
            case DisplayList::Kind::Draw: {
                PlanEntry entry;
                entry.kind = PlanEntry::Kind::Draw;
                entry.draw.draw = command.draw;
                entry.draw.transform = transform;
                entry.draw.opacity = opacity;
                entry.draw.clip = clip;
                const Rect draw_bounds =
                    list.command_bounds(command);
                const Rect transformed_bounds =
                    transform_bounds(draw_bounds, transform);
                const Rect bounds =
                    transformed_bounds.intersection(clip);
                entry.draw.bounds = bounds;
                if (is_material_draw(command.draw)) {
                    entry.draw.coverage_bounds = transformed_bounds;
                    if (!open_material_groups.empty()) {
                        entry.draw.material_group =
                            open_material_groups.back();
                    }
                }
                for (Rect& group : group_bounds) {
                    group = group.unite(bounds);
                }
                const std::size_t entry_index = plan.entries.size();
                push_entry(entry);
                ++plan.draw_count;
                if (command.draw.form == DisplayList::Draw::Form::Text) {
                    plan.text_glyph_count = std::min(
                        std::uint32_t(0xFFFFFFFF),
                        plan.text_glyph_count +
                            static_cast<std::uint32_t>(
                                command.draw.layout.glyphs().size()));
                }
                if (entry.draw.material_group >= 0 || is_material_draw(command.draw)) {
                    ++plan.material_draw_count;
                }
                if (entry.draw.material_group >= 0) {
                    MaterialGroupPlan& group =
                        plan.material_groups[std::size_t(
                            entry.draw.material_group)];
                    group.members.push_back(entry_index);
                    group.bounds = group.bounds.unite(
                        entry.draw.coverage_bounds);
                }
                break;
            }
            }
        }
    }
};

} // namespace

Result<RenderPlan> build_render_plan(const RenderFrame& frame) {
    PlanBuilder builder(frame);
    builder.walk();
    if (!builder.failure.empty()) {
        return std::unexpected(Error(ErrorCode::Unsupported,
                                    builder.failure));
    }
    RenderPlan plan = std::move(builder.plan);
    plan.full_damage = frame.full_damage();
    return plan;
}

} // namespace fluido
