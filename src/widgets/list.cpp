// Port of widgets/list.rs: navigation list and table. See list.hpp.

#include <fluido/widgets/list.hpp>

#include <algorithm>
#include <cmath>

namespace fluido {

bool nav_list(Ui& ui, std::size_t* selected, const std::vector<NavItem>& items) {
    const std::size_t before = *selected;
    const float w = ui.available_width();
    constexpr float h = 38.0f;
    const Id id = ui.make_id("nav");
    const float old_spacing = ui.spacing;
    ui.spacing = 2.0f;
    const float top = ui.next_pos().y;
    // In points, so the highlight stops where its motion no longer shows.
    const float row = h + 2.0f;
    Spring spring = ui.ctx->get<Spring>(id);
    if (spring.step_within(
            static_cast<float>(*selected) * row,
            ui.ctx->tuning(Tuning::make(0.34f, 0.78f)), ui.ctx->dt, POINTS)) {
        ui.ctx->request_repaint();
    }
    ui.ctx->set(id, spring);
    const float y = spring.value;
    const float v = spring.velocity / row;
    const Color accent =
        ui.ctx->theme.accent.lerp(Color::WHITE(), 0.35f * ui.surface.darkness());
    // The highlight stretches along its way.
    const float s = std::min(std::abs(v) * 0.9f, 9.0f);
    const Rect hl = Rect::from_min_size(vec2(ui.cursor.x, top + y), vec2(w, h))
                        .expand2(vec2(-s * 0.2f, s * 0.35f));
    const Color c = ui.surface.strong_fill_color();
    ui.painter().fill(hl, Corner::capsule(), c);
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& [icon, label] = items[i];
        const Response r = ui.allocate_response(vec2(w, h), Sense::Press);
        ui.ctx->focusable(r.id);
        if (r.clicked) {
            *selected = i;
        }
        if (Node* n = ui.access(r.id, Role::Tab, r.rect)) {
            n->set_label(std::string(label)).set_selected(*selected == i);
        }
        if (r.hovered) {
            ui.ctx->cursor = Cursor::Pointer;
        }
        const float hov = ui.ctx->animate_bool(r.id.with("h"), r.hovered && i != *selected, Tuning::SNAP());
        const float on = ui.ctx->animate_bool(r.id.with("on"), i == *selected, Tuning::SNAP());
        const Weight weight = i == *selected ? Weight::Semibold : Weight::Medium;
        const TextStyle st = TextStyle::make(ui.ctx->theme.body_size).with_weight(weight);
        auto l = ui.layout_text(label, st);
        const Color f = ui.surface.fill_color();
        const Color t = ui.surface.text_color();
        Painter p = ui.painter();
        p.fill(r.rect, Corner::capsule(), f.fade(hov * 0.7f));
        p.icon(vec2(r.rect.min.x + 22.0f, r.rect.center().y), 18.0f, icon, t.lerp(accent, on));
        p.text(vec2(r.rect.min.x + 42.0f, r.rect.center().y - l->size.y * 0.5f), l, t);
        ui.focus_ring(r.id, r.rect, Corner::capsule());
    }
    ui.spacing = old_spacing;
    const bool changed = before != *selected;
    if (changed) {
        ui.ctx->request_relayout();
    }
    return changed;
}

void table(
    Ui& ui,
    const std::vector<std::string_view>& header,
    const std::vector<std::vector<std::string>>& rows) {
    const std::size_t n = std::max(header.size(), std::size_t{1});
    const float w = ui.available_width() / static_cast<float>(n);
    const Color tc = ui.surface.text_color();
    const Color sc = ui.surface.secondary_color();
    const Color sep = ui.surface.separator_color();
    const TextStyle hs = TextStyle::make(12.0f).with_weight(Weight::Semibold);
    const TextStyle bs = TextStyle::make(ui.ctx->theme.body_size);
    const float total = ui.available_width();
    const float old_spacing = ui.spacing;
    ui.spacing = 0.0f;
    const auto line = [&](const std::vector<std::string_view>& cells, const TextStyle& st,
                          Color c, float row_h, std::size_t i) {
        const Response r = ui.allocate_response(vec2(total, row_h), Sense::Hover);
        const float hov = ui.ctx->animate_bool(r.id, r.hovered && i > 0, Tuning::SNAP());
        std::vector<std::shared_ptr<const TextLayout>> ls;
        ls.reserve(cells.size());
        for (const auto& t : cells) {
            ls.push_back(ui.layout_text(t, st));
        }
        const Color f = ui.surface.fill_color();
        Painter p = ui.painter();
        p.fill(r.rect.expand2(vec2(8.0f, 0.0f)), 8.0f, f.fade(hov * 0.8f));
        for (std::size_t k = 0; k < ls.size(); ++k) {
            p.text(
                vec2(r.rect.min.x + w * static_cast<float>(k), r.rect.center().y - ls[k]->size.y * 0.5f),
                ls[k], c);
        }
        p.fill(
            Rect{
                vec2(r.rect.min.x, r.rect.max.y - 0.5f),
                vec2(r.rect.max.x, r.rect.max.y + 0.5f)},
            0.0f, sep);
    };
    line(header, hs, sc, 28.0f, 0);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        std::vector<std::string_view> cells;
        cells.reserve(rows[i].size());
        for (const auto& cell : rows[i]) {
            cells.push_back(cell);
        }
        line(cells, bs, tc, 34.0f, i + 1);
    }
    ui.spacing = old_spacing;
}

}  // namespace fluido
