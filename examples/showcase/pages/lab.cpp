// A lens to drag over the wallpaper, with a slider for every parameter of
// its material. Port of pages/lab.rs.

#include "pages.hpp"

#include <fluido/widgets/button.hpp>
#include <fluido/widgets/slider.hpp>

#include <cstdio>

namespace fluido::showcase {

namespace {

/// Height of the parameter panel.
constexpr float PANEL_HEIGHT = 374.0f;

/// Three columns of sliders, one per parameter.
void parameters(PagesState::Lab& state, Ui& ui) {
    Material& m = state.material;
    struct SliderSpec {
        const char* name;
        float* value;
        float min;
        float max;
    };
    const std::vector<SliderSpec> sliders = {
        {"Refraction", &m.refraction, 0.0f, 80.0f},
        {"Depth", &m.depth, 1.0f, 60.0f},
        {"Outer ring", &m.outer_refraction, 0.0f, 20.0f},
        {"Dispersion", &m.dispersion, 0.0f, 0.5f},
        {"Blur", &m.blur, 0.0f, 24.0f},
        {"Magnify", &m.magnify, 0.6f, 2.0f},
        {"Saturation", &m.saturation, 0.0f, 2.5f},
        {"Light floor", &m.light_range.first, 0.0f, 0.95f},
        {"Rim", &m.rim, 0.0f, 1.0f},
        {"Rim width", &m.rim_width, 0.3f, 4.0f},
        {"Dark edge", &m.dark_edge, 0.0f, 1.0f},
        {"Light spill", &m.light_spill, 0.0f, 1.0f},
        {"Inner glow", &m.inner_glow, 0.0f, 1.0f},
        {"Inner shade", &m.inner_shadow, 0.0f, 0.5f},
        {"Shadow", &m.shadow, 0.0f, 0.6f},
        {"Shadow color", &m.shadow_tint, 0.0f, 1.0f},
        {"Shadow size", &m.shadow_radius, 2.0f, 60.0f},
        {"Liquidity", &m.liquidity, 0.0f, 1.0f},
        {"Lens size", &state.size, 60.0f, 260.0f},
    };
    const std::size_t rows = (sliders.size() + 2) / 3;
    ui.grid(3, 26.0f, [&](Ui& column_ui, std::size_t column) {
        column_ui.spacing = 4.0f;
        const std::size_t first = column * rows;
        const std::size_t last = std::min(first + rows, sliders.size());
        for (std::size_t i = first; i < last; ++i) {
            const SliderSpec& spec = sliders[i];
            column_ui.horizontal([&](Ui& row) {
                const float width = row.max_rect.width();
                row.vertical(90.0f, [name = spec.name](Ui& label) {
                    label.caption(name);
                });
                Slider slider(spec.value, spec.min, spec.max);
                slider.set_width(std::max(width - 100.0f, 60.0f));
                row.add(slider);
            });
        }
    });
}

/// The lens follows the pointer on springs and stretches with its speed.
void lens(PagesState::Lab& state, Context& ctx, const Rect& area) {
    const std::size_t layer = ctx.layer(Id::make("lab"), Order::Content);
    const Vec2 size = vec2(state.size * 1.7f, state.size);
    const Rect rect = Rect::from_center_size(state.position, size);
    const Response response =
        ctx.interact(Id::make("lens"), rect, Rect::EVERYTHING(), layer, Sense::Drag);
    if (response.held) {
        state.position =
            (state.position + response.delta).max(area.min).min(area.max);
        ctx.request_repaint();
    }
    // Liquid glass trails the pointer on a looser spring and stretches more
    // with its speed. At 0 it follows like a rigid piece.
    const float liquidity = std::clamp(state.material.liquidity, 0.0f, 1.0f);
    const auto mix = [liquidity](float a, float b) { return a + (b - a) * liquidity; };
    const float damping = mix(1.0f, 0.38f);
    const float response_time = mix(0.14f, 0.30f);
    const Spring2d motion = ctx.animate_vec2(
        Id::make("lens position"), state.position, Tuning::make(response_time, damping));
    const Vec2 velocity = motion.velocity();
    const float give = 2.0f * liquidity;
    const float limit = 0.1f + 0.2f * liquidity;
    const Vec2 stretch = vec2(
        std::min(std::abs(velocity.x) / 5000.0f * give, limit),
        std::min(std::abs(velocity.y) / 5000.0f * give, limit));
    const Rect body = Rect::from_center_size(
        motion.value(),
        vec2(
            size.x * (1.0f + stretch.x - stretch.y * 0.6f),
            size.y * (1.0f + stretch.y - stretch.x * 0.6f)));
    Glass glass = Glass::make(body, Corner::radius_of(state.size * 0.36f), state.material);
    glass.light_bend = std::clamp(velocity.x / 2500.0f, -0.5f, 0.5f);
    const Backdrop backdrop = ctx.prepare_glass(Id::make("lens"), glass, true);
    auto label = ctx.text.layout("Drag me", TextStyle::make(17.0f).with_weight(Weight::Semibold));
    Painter painter = ctx.painter(layer, Rect::EVERYTHING());
    painter.glass(glass);
    painter.text_centered(body, label, backdrop.surface().text_color(), 1.0f);
}

}  // namespace

void show_lab(PagesState::Lab& state, Context& ctx, const FrameInfo& info, const Rect& area) {
    lens(state, ctx, area);
    const Rect panel = Rect::from_min_size(
        vec2(area.min.x, area.max.y - 14.0f - PANEL_HEIGHT),
        vec2(area.width() - 14.0f, PANEL_HEIGHT));
    Panel controls(Id::make("lab panel"), panel);
    controls.set_padding(18.0f);
    std::move(controls).show(ctx, [&](Ui& ui) {
        ui.horizontal([&](Ui& row) {
            row.subheading("Material");
            const std::pair<const char*, Material> presets[] = {
                {"Regular", Material::REGULAR},
                {"Clear", Material::CLEAR},
                {"Thick", Material::THICK},
                {"Lens", Material::LENS},
            };
            for (const auto& [name, material] : presets) {
                Button button(name);
                button.small();
                if (row.add(button).clicked) {
                    state.material = material;
                }
            }
        });
        parameters(state, ui);
        char gpu[32];
        if (info.gpu.gpu_ms) {
            std::snprintf(gpu, sizeof(gpu), "%.1f ms", *info.gpu.gpu_ms);
        } else {
            std::snprintf(gpu, sizeof(gpu), "not measured");
        }
        const char* quality = "";
        switch (info.gpu.quality) {
            case Quality::Reduced: quality = ", reduced quality"; break;
            case Quality::Low: quality = ", low quality"; break;
            default: break;
        }
        char stats[256];
        std::snprintf(
            stats, sizeof(stats),
            "Last frame: UI %.2f ms, GPU %s, %u render passes, %u glass elements%s",
            info.ui_ms, gpu, info.gpu.passes, info.gpu.glasses, quality);
        ui.caption(stats);
    });
}

}  // namespace fluido::showcase
