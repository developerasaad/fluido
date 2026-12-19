// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Material contract tests (IMPLEMENTATION.txt 9.1/9.4, CPU side): the
// tagged material value's validation and effect reach, the painter's
// recording of frost/glass draws and explicit material groups, the reach
// inside the command footprints, and the render plan's group tagging and
// coverage bounds.

#include "render_plan.hpp"
#include "scene.hpp"

#include "test_harness.hpp"

#include <fluido/graphics/painter.hpp>

using namespace fluido;

namespace {

const SurfaceId kSurface{1, 1};

RenderFrameInfo frame_info(Size logical, PixelSize pixels, float scale) {
    RenderFrameInfo info;
    info.surface = kSurface;
    info.scene_generation = 1;
    info.logical_size = logical;
    info.pixel_size = pixels;
    info.scale = Scale{scale};
    return info;
}

FrostMaterial make_frost(float sigma, float weight) {
    FrostMaterial frost;
    frost.blur_sigma = sigma;
    frost.tint_color = Color::from_srgb8(0xFF, 0xFF, 0xFF, 255);
    frost.tint_weight = weight;
    frost.opacity = 1.0F;
    return frost;
}

GlassMaterial make_glass(float sigma, float weight) {
    GlassMaterial glass;
    glass.frost = make_frost(sigma, weight);
    glass.edge_width = 4.0F;
    glass.max_offset = 2.0F;
    glass.highlight = 0.18F;
    glass.edge_darkening = 0.10F;
    return glass;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    // Material validity and tagged alternatives.
    {
        const Material solid =
            Material::solid(SolidMaterial{Color::from_linear(1, 1, 1, 1)});
        CHECK(solid.is_solid());
        CHECK(solid.is_valid());
        CHECK_EQ(solid.effect_reach(), 0.0F);

        const Material frost = Material::frost(make_frost(9.0F, 0.76F));
        CHECK(frost.is_frost());
        CHECK(!frost.is_glass());
        CHECK(frost.is_valid());
        // 3 sigma support.
        CHECK_NEAR(frost.effect_reach(), 27.0F, 1e-4);

        const Material glass = Material::glass(make_glass(8.0F, 0.48F));
        CHECK(glass.is_glass());
        CHECK(glass.is_valid());
        // max(3 sigma, edge + offset) for the GlassFunctional recipe.
        CHECK_NEAR(glass.effect_reach(), 24.0F, 1e-4);
        // Shadow reach widens the footprint of the recipe.
        GlassMaterial with_shadow = make_glass(8.0F, 0.48F);
        with_shadow.frost.shadow = ShadowSpec{5.0F, 10.0F, 0.18F};
        const Material shadowed = Material::glass(with_shadow);
        CHECK_NEAR(shadowed.effect_reach(), 3.0F * 10.0F + 5.0F, 1e-4);

        // Invalid values are rejected once at the owner.
        FrostMaterial bad = make_frost(9.0F, 1.5F);
        CHECK(!Material::frost(bad).is_valid());
        bad = make_frost(std::nan(""), 0.5F);
        CHECK(!Material::frost(bad).is_valid());
        GlassMaterial bad_glass = make_glass(8.0F, 0.48F);
        bad_glass.dispersion = 1.7F;
        CHECK(!Material::glass(bad_glass).is_valid());
        bad_glass = make_glass(8.0F, 0.48F);
        bad_glass.max_offset = -1.0F;
        CHECK(!Material::glass(bad_glass).is_valid());
        SolidMaterial bad_solid;
        bad_solid.color = Color::from_linear(std::nan(""), 0, 0, 1);
        CHECK(!Material::solid(bad_solid).is_valid());
    }

    // Recording a frost/glass draw and an explicit material group.
    {
        Painter painter;
        painter.draw_material(
            Shape::rounded_rect(Rect{Point{10.0F, 10.0F}, Size{30.0F, 20.0F}},
                                7.0F),
            Material::frost(make_frost(5.0F, 0.68F)));
        {
            auto group = painter.material_group(MaterialGroupId{7}, 8.0F);
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{50.0F, 10.0F},
                                         Size{20.0F, 20.0F}},
                                    9.0F),
                Material::glass(make_glass(8.0F, 0.48F)));
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{80.0F, 10.0F},
                                         Size{20.0F, 20.0F}},
                                    9.0F),
                Material::glass(make_glass(8.0F, 0.48F)));
        }
        const Result<RenderFrame> frame =
            painter.finish(frame_info(Size{160.0F, 60.0F},
                                      PixelSize{160, 60}, 1.0F));
        CHECK(frame.has_value());
        const DisplayList& list = frame->display_list();
        CHECK(list.is_balanced());
        // Frost draw, push, two grouped draws, pop.
        CHECK(list.commands().size() == 5);
        CHECK(list.commands()[0].draw.material.is_frost());
        CHECK(list.commands()[1].kind ==
              DisplayList::Kind::PushMaterialGroup);
        CHECK(list.commands()[1].material_group == MaterialGroupId{7});
        CHECK_NEAR(list.commands()[1].merge_distance, 8.0F, 1e-6);
        CHECK(list.commands()[2].draw.material.is_glass());
        CHECK(list.commands()[4].kind ==
              DisplayList::Kind::PopMaterialGroup);

        // The command footprint of a material draw carries the reach: the
        // glass bounds are widened by the effect reach of the recipe.
        const Rect bounds = list.command_bounds(list.commands()[2]);
        const Rect shape_bounds = list.commands()[2].draw.shape.bounds;
        CHECK_NEAR(bounds.size.width,
                   shape_bounds.size.width + 2.0F * 24.0F, 1e-3);
    }

    // Invalid group input fails the recording.
    {
        Painter painter;
        (void)painter.material_group(MaterialGroupId{0}, 8.0F);
        CHECK(!painter.finish(frame_info(Size{40.0F, 40.0F},
                                         PixelSize{40, 40}, 1.0F))
                  .has_value());
    }
    {
        Painter painter;
        (void)painter.material_group(MaterialGroupId{1}, -1.0F);
        CHECK(!painter.finish(frame_info(Size{40.0F, 40.0F},
                                         PixelSize{40, 40}, 1.0F))
                  .has_value());
    }

    // The render plan tags group membership and coverage bounds.
    {
        Painter painter;
        painter.draw_material(
            Shape::rounded_rect(Rect{Point{4.0F, 4.0F}, Size{24.0F, 16.0F}},
                                7.0F),
            Material::frost(make_frost(5.0F, 0.68F)));
        {
            auto group = painter.material_group(MaterialGroupId{9}, 6.0F);
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{40.0F, 4.0F},
                                         Size{20.0F, 16.0F}},
                                    8.0F),
                Material::glass(make_glass(8.0F, 0.48F)));
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{70.0F, 4.0F},
                                         Size{20.0F, 16.0F}},
                                    8.0F),
                Material::glass(make_glass(8.0F, 0.48F)));
        }
        const Result<RenderFrame> frame =
            painter.finish(frame_info(Size{120.0F, 40.0F},
                                      PixelSize{120, 40}, 1.0F));
        CHECK(frame.has_value());
        const Result<RenderPlan> plan = build_render_plan(frame.value());
        CHECK(plan.has_value());
        CHECK_EQ(plan->material_groups.size(), std::size_t(1));
        const MaterialGroupPlan& group = plan->material_groups[0];
        CHECK(group.id == MaterialGroupId{9});
        CHECK_NEAR(group.merge_distance, 6.0F, 1e-6);
        CHECK_EQ(group.members.size(), std::size_t(2));
        CHECK(group.bounds.size.width > 40.0F); // union incl. the reach

        // Every member draw carries the group index and the coverage
        // bounds; the ungrouped frost draw does not.
        int grouped = 0;
        for (const PlanEntry& entry : plan->entries) {
            if (entry.kind != PlanEntry::Kind::Draw) {
                continue;
            }
            if (entry.draw.draw.material.is_frost()) {
                CHECK_EQ(entry.draw.material_group, -1);
                CHECK(!entry.draw.coverage_bounds.is_empty());
            } else {
                CHECK_EQ(entry.draw.material_group, 0);
                CHECK(!entry.draw.coverage_bounds.is_empty());
                ++grouped;
            }
        }
        CHECK_EQ(grouped, 2);
    }

    // Damage diff of a moved glass draw includes the reach on both sides.
    {
        const auto record = [&](float x) {
            Painter painter;
            painter.draw_material(
                Shape::rounded_rect(Rect{Point{x, 4.0F}, Size{20.0F, 16.0F}},
                                    8.0F),
                Material::glass(make_glass(8.0F, 0.48F)));
            RenderFrameInfo info =
                frame_info(Size{120.0F, 40.0F}, PixelSize{120, 40}, 1.0F);
            info.full_damage = false;
            return painter.finish(info);
        };
        const Result<RenderFrame> a = record(10.0F);
        const Result<RenderFrame> b = record(14.0F);
        CHECK(a.has_value());
        CHECK(b.has_value());

        SurfaceSceneState state;
        state.last_list = a->display_list();
        state.extent = PixelSize{120, 40};
        state.last_scale = Scale{1.0F};
        state.has_last = true;
        const DamageRegion damage =
            compute_scene_damage(state, b.value());
        CHECK(!damage.is_full());
        const Rect bounds = damage.bounding_rect(PixelSize{120, 40});
        // The reach expands both sides: the new footprint reaches to
        // 34 + 24 and the old to 30 + 24; the target clips the left at 0.
        CHECK_NEAR(bounds.right(), 58.0F, 1e-3);
        CHECK_NEAR(bounds.left(), 0.0F, 1e-3);
        CHECK(bounds.size.width < 120.0F); // partial, not the full target
    }

    return ::fluido::test::summary("graphics_material_tests");
}
