#include <fluido/widgets/button.hpp>
#include <fluido/widgets/popup.hpp>

#include <algorithm>
#include <cmath>

namespace fluido {

namespace {

constexpr float FRAC_PI_4 = 0.78539816339744830962f;
constexpr float FRAC_PI_2 = 1.57079632679489661923f;

}  // namespace

// --- Button --------------------------------------------------------------------

Button::Button(std::string_view label) : label_(label) {}

Button Button::icon_only(Icon icon) {
    Button b("");
    b.icon_ = icon;
    return b;
}

Button& Button::set_icon(Icon icon) {
    icon_ = icon;
    return *this;
}

Button& Button::set_kind(ButtonKind kind) {
    kind_ = kind;
    return *this;
}

Button& Button::prominent() {
    return set_kind(ButtonKind::Prominent);
}

Button& Button::clear() {
    return set_kind(ButtonKind::Clear);
}

Button& Button::plain() {
    return set_kind(ButtonKind::Plain);
}

Button& Button::tinted(Color color) {
    kind_ = ButtonKind::Glass;
    tint_ = color;
    return *this;
}

Button& Button::set_size(ButtonSize size) {
    size_ = size;
    return *this;
}

Button& Button::small() {
    return set_size(ButtonSize::Small);
}

Button& Button::large() {
    return set_size(ButtonSize::Large);
}

Button& Button::set_corner(const Corner& corner) {
    corner_ = corner;
    return *this;
}

Button& Button::set_min_width(float width) {
    min_width_ = width;
    return *this;
}

Button& Button::set_width(float width) {
    width_ = width;
    return *this;
}

Button& Button::set_selected(bool on) {
    selected_ = on;
    return *this;
}

Button& Button::set_id(Id id) {
    id_ = id;
    return *this;
}

std::tuple<float, float, float, float> Button::metrics(const Context& ctx) const {
    const float h = ctx.theme.control_height;
    switch (size_) {
        case ButtonSize::Small: return {h * 0.8f, 12.0f, 14.0f, 11.0f};
        case ButtonSize::Regular: return {h, 14.0f, 17.0f, 15.0f};
        case ButtonSize::Large: return {h * 1.36f, 16.0f, 21.0f, 22.0f};
    }
    return {h, 14.0f, 17.0f, 15.0f};
}

Response Button::ui(Ui& ui) {
    const auto [h, font, icon_size, pad] = metrics(*ui.ctx);
    const TextStyle st = TextStyle::make(font).with_weight(Weight::Semibold);
    std::shared_ptr<const TextLayout> text;
    if (!label_.empty()) {
        text = ui.layout_text(label_, st);
    }
    const float tw = text ? text->size.x : 0.0f;
    const float gap = icon_ && text ? 7.0f : 0.0f;
    const float iw = icon_ ? icon_size : 0.0f;
    float w = text ? std::max(tw + gap + iw + pad * 2.0f, min_width_) : h;
    if (width_) {
        w = *width_;
    }
    const Rect rect = ui.allocate(vec2(w, h));
    const Id widget_id = id_ ? *id_ : ui.next_id();
    Response r = ui.interact(widget_id, rect, Sense::Click);
    if (Node* n = ui.access(widget_id, Role::Button, rect)) {
        n->set_label(label_.empty() ? std::string(icon_ ? icon_name(*icon_) : "") : std::string(label_));
        if (selected_) {
            n->set_selected(true);
        }
    }
    if (ui.enabled) {
        ui.ctx->focusable(widget_id);
    }
    if (r.hovered) {
        ui.ctx->cursor = Cursor::Pointer;
    }

    const float strength = ui.enabled ? 1.0f : 0.0f;
    const PressEffect gel = PressEffect::update(*ui.ctx, r, strength);
    const bool on_glass = ui.surface.is_glass();
    const Color accent = ui.ctx->theme.accent;
    std::optional<Color> fill;
    if (kind_ == ButtonKind::Prominent) {
        fill = accent;
    } else if (tint_) {
        fill = *tint_;
    }
    if (selected_ && !fill) {
        fill = accent;
    }
    Color color = ui.surface.text_color();
    const Material theme_regular = ui.ctx->theme.regular;
    const Material theme_clear = ui.ctx->theme.clear;
    if (kind_ == ButtonKind::Plain) {
        color = accent;
        const float a = gel.hover * 0.8f + gel.amount * 0.8f;
        const Color f = ui.surface.fill_color().fade(a);
        ui.painter().fill(gel.rect, corner_, f);
    } else if (on_glass) {
        // Glass on glass muddies both. On a glass surface buttons are fills.
        const Color base = fill ? *fill : ui.surface.fill_color();
        const Color lit = Color::white(0.05f * gel.hover + 0.08f * std::max(gel.amount, 0.0f));
        Painter p = ui.painter();
        p.fill(gel.rect, corner_, base);
        p.fill(gel.rect, corner_, lit);
        if (fill) {
            color = Color::WHITE();
        }
    } else {
        Material m = kind_ == ButtonKind::Clear ? theme_clear : theme_regular;
        if (fill) {
            m = button_tinted(m, *fill);
        }
        Glass g = Glass::make(gel.rect, corner_, m);
        const Backdrop a = ui.ctx->prepare_glass(widget_id, g, true);
        gel.apply(g);
        color = fill ? Color::WHITE() : a.surface().text_color();
        ui.painter().glass(g);
    }

    const Vec2 c = gel.rect.center();
    const float total = (tw + gap + iw) * gel.scale;
    float x = c.x - total * 0.5f;
    Painter p = ui.painter();
    if (icon_) {
        p.icon(vec2(x + iw * gel.scale * 0.5f, c.y), icon_size * gel.scale, *icon_, color);
        x += (iw + gap) * gel.scale;
    }
    if (text) {
        const Rect tr = Rect::from_center_size(
            vec2(x + tw * gel.scale * 0.5f, c.y), text->size);
        p.text_centered(tr, text, color, gel.scale);
    }
    ui.focus_ring(widget_id, gel.rect, corner_);
    return r;
}

Material button_tinted(Material m, Color c) {
    m.tint = c.alpha(0.86f);
    m.inner_glow = 0.15f;
    m.rim = 0.8f;
    m.shadow_tint = 0.7f;
    return m;
}

// --- ButtonGroup ------------------------------------------------------------------

ButtonGroup::ButtonGroup(const std::vector<std::pair<Icon, std::string_view>>& items)
    : items_(items) {}

std::optional<std::size_t> ButtonGroup::show(Ui& ui) const {
    const float h = ui.ctx->theme.control_height + 4.0f;
    const float cell = h + 4.0f;
    const float n = static_cast<float>(items_.size());
    const Rect rect = ui.allocate(vec2(cell * n, h));
    const Id id = ui.next_id();
    std::optional<std::size_t> clicked;
    std::vector<std::pair<PressEffect, Rect>> gels;
    gels.reserve(items_.size());
    Rect bar = rect;
    float press = 0.0f;
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const Rect r = Rect::from_min_size(
            vec2(rect.min.x + cell * static_cast<float>(i), rect.min.y), vec2(cell, h));
        const Response res = ui.interact(id.with(i), r, Sense::Click);
        if (Node* node = ui.access(res.id, Role::Button, r)) {
            node->set_label(std::string(items_[i].second));
        }
        ui.ctx->focusable(res.id);
        if (res.clicked) {
            clicked = i;
        }
        const PressEffect g = PressEffect::update(*ui.ctx, res, 1.0f);
        press = std::max(press, g.amount);
        if (std::abs(g.amount) > 0.001f) {
            // The whole bar swells around the pressed item.
            bar = bar.union_with(g.rect.shrink2(vec2(0.0f, 1.0f)));
        }
        if (res.hovered) {
            tooltip(*ui.ctx, res.id, r, items_[i].second);
        }
        gels.emplace_back(g, r);
    }
    const Material m = ui.ctx->theme.regular;
    Glass glass = Glass::make(bar, Corner::capsule(), m);
    const Backdrop a = ui.ctx->prepare_glass(id, glass, true);
    glass.brightness = 0.02f * press;
    glass.glow = [&]() -> std::optional<std::pair<Vec2, float>> {
        std::optional<std::pair<Vec2, float>> best;
        for (const auto& [g, r] : gels) {
            if (g.glow && (!best || g.glow->second > best->second)) {
                best = g.glow;
            }
        }
        return best;
    }();
    const Color color = a.surface().text_color();
    const Color hl = a.surface().fill_color();
    Painter p = ui.painter();
    p.glass(glass);
    for (std::size_t i = 0; i < gels.size(); ++i) {
        const auto& [g, r] = gels[i];
        p.fill(r.shrink(4.0f), Corner::capsule(), hl.fade(g.hover * 0.8f));
        p.icon(g.rect.center(), 18.0f * g.scale, items_[i].first, color);
    }
    return clicked;
}

// --- SplitButton ---------------------------------------------------------------------

SplitButton::SplitButton(Icon icon, const std::vector<std::pair<Icon, Color>>& items)
    : icon_(icon), items_(items) {}

std::optional<std::size_t> SplitButton::show(Ui& ui) const {
    const float d = 52.0f;
    const float gap = 12.0f;
    const float n = static_cast<float>(items_.size());
    const Rect rect = ui.allocate(vec2(d + (d + gap) * n, d));
    const Id id = ui.next_id();
    bool open = ui.ctx->get<bool>(id);
    const Rect home = Rect::from_min_size(rect.min, Vec2::splat(d));
    const Response main = ui.interact(id.with("main"), home, Sense::Click);
    if (main.clicked) {
        open = !open;
    }
    if (Node* node = ui.access(main.id, Role::Button, home)) {
        node->set_label(std::string(icon_name(icon_))).set_expanded(open);
    }
    ui.ctx->set(id, open);
    const PressEffect gel = PressEffect::update(*ui.ctx, main, 1.0f);
    std::optional<std::size_t> clicked;
    std::vector<GlassShape> shapes;
    shapes.push_back(GlassShape::make(gel.rect, Corner::capsule()));
    struct Face {
        PressEffect gel;
        Icon icon;
        float t;
    };
    std::vector<Face> faces;
    float lead = 0.0f;
    float tail = 1.0f;
    for (std::size_t i = 0; i < items_.size(); ++i) {
        // Each drop leaves a little later than the one before.
        const float t = ui.ctx->animate(
            id.with("drop", static_cast<std::uint64_t>(i)),
            open ? 1.0f : 0.0f,
            Tuning::make(0.40f + 0.055f * static_cast<float>(i), 0.72f));
        lead = std::max(lead, std::clamp(t, 0.0f, 1.0f));
        tail = std::min(tail, std::clamp(t, 0.0f, 1.0f));
        const float x = home.min.x + (d + gap) * static_cast<float>(i + 1) * t;
        const float size = d * (0.45f + 0.55f * std::clamp(t, 0.0f, 1.0f));
        const Rect r = Rect::from_center_size(
            vec2(x + d * 0.5f, home.center().y), Vec2::splat(size));
        const Rect hit = open ? r : Rect::NOTHING();
        const Response res =
            ui.interact(id.with("item", static_cast<std::uint64_t>(i)), hit,
                        open ? Sense::Click : Sense::Hover);
        if (open) {
            if (Node* node = ui.access(res.id, Role::Button, r)) {
                node->set_label(std::string(icon_name(items_[i].first)));
            }
        }
        Response shaped = res;
        shaped.rect = r;
        const PressEffect g =
            PressEffect::update(*ui.ctx, shaped, open ? 1.0f : 0.0f);
        if (res.clicked) {
            clicked = i;
            ui.ctx->set(id, false);
        }
        shapes.push_back(
            GlassShape::make(g.rect, Corner::capsule())
                .tinted(items_[i].second.alpha(0.62f * std::clamp(t, 0.0f, 1.0f))));
        faces.push_back(Face{g, items_[i].first, t});
    }
    // The pull between drops exists only while they are in motion: none
    // while they sit inside the main one, none once they have parted.
    const float part = smoothstep(0.55f, 0.96f, tail);
    const float fuse = 22.0f * smoothstep(0.0f, 0.25f, lead) * (1.0f - part);
    const Material m = ui.ctx->theme.regular;
    Glass glass = Glass::group(std::move(shapes), m).with_fuse(fuse);
    const Backdrop a = ui.ctx->prepare_glass(id, glass, true);
    glass.brightness = 0.02f * std::max(gel.amount, 0.0f);
    glass.glow = [&]() -> std::optional<std::pair<Vec2, float>> {
        std::optional<std::pair<Vec2, float>> best;
        for (const Face& f : faces) {
            if (f.gel.glow && (!best || f.gel.glow->second > best->second)) {
                best = f.gel.glow;
            }
        }
        if (gel.glow && (!best || gel.glow->second > best->second)) {
            best = gel.glow;
        }
        return best;
    }();
    const Color color = a.surface().text_color();
    const float rot = ui.ctx->animate(id.with("rot"), open ? 1.0f : 0.0f, Tuning::BOUNCY());
    Painter p = ui.painter();
    p.glass(glass);
    const Vec2 c = gel.rect.center();
    // Plus that turns into a cross.
    const float a0 = rot * FRAC_PI_4;
    if (icon_ == Icon::Plus) {
        for (int k = 0; k < 2; ++k) {
            const float angle = a0 + static_cast<float>(k) * FRAC_PI_2;
            const Vec2 v = vec2(std::cos(angle), std::sin(angle)) * 8.5f * gel.scale;
            p.line(c - v, c + v, 2.4f, color);
        }
    } else {
        p.icon(c, 22.0f * gel.scale, icon_, color);
    }
    for (const Face& f : faces) {
        const float k = std::clamp((f.t - 0.35f) / 0.5f, 0.0f, 1.0f);
        p.icon(
            f.gel.rect.center(), 22.0f * f.gel.scale * (0.6f + 0.4f * k), f.icon,
            Color::white(k));
    }
    return clicked;
}

// --- Ui conveniences (from button.rs) ------------------------------------------

Response Ui::button(std::string_view label) {
    Button b(label);
    return add(b);
}

Response Ui::prominent_button(std::string_view label) {
    Button b(label);
    b.prominent();
    return add(b);
}

Response Ui::icon_button(Icon icon) {
    Button b = Button::icon_only(icon);
    return add(b);
}

Response Ui::link(std::string_view label) {
    const TextStyle st =
        TextStyle::make(ctx->theme.body_size).with_weight(Weight::Medium);
    auto l = layout_text(label, st);
    Response r = allocate_response(l->size, Sense::Click);
    if (Node* n = access(r.id, Role::Link, r.rect)) {
        n->set_label(std::string(label));
    }
    const Color c = ctx->theme.accent;
    const float u = ctx->animate_bool(r.id.with("u"), r.hovered, Tuning::SNAP());
    if (r.hovered) {
        ctx->cursor = Cursor::Pointer;
    }
    ctx->focusable(r.id);
    Painter p = painter();
    p.text(r.rect.min, l, c);
    const float y = r.rect.max.y - 1.0f;
    const float w = r.rect.width();
    p.line(vec2(r.rect.min.x, y), vec2(r.rect.min.x + w * u, y), 1.2f, c.fade(u));
    focus_ring(r.id, r.rect, Corner::radius_of(4.0f));
    return r;
}

Response Ui::hyperlink(std::string_view label, std::string_view url) {
    Response r = link(label);
    if (r.clicked) {
        ctx->host_commands.push_back(HostCommand::open_url(std::string(url)));
    }
    return r;
}

}  // namespace fluido
