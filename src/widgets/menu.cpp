// Port of widgets/menu.rs. See menu.hpp.

#include <fluido/widgets/menu.hpp>

#include <fluido/accessibility.hpp>
#include <fluido/animation.hpp>
#include <fluido/context.hpp>
#include <fluido/paint.hpp>
#include <fluido/text.hpp>
#include <fluido/theme.hpp>
#include <fluido/widgets/popup.hpp>
#include <fluido/widgets/press.hpp>

#include <algorithm>
#include <cmath>
#include <string>

namespace fluido {

MenuItem::MenuItem(std::string_view label)
    : label_(label) {}

MenuItem& MenuItem::set_icon(Icon icon) {
    icon_ = icon;
    return *this;
}

MenuItem& MenuItem::set_shortcut(std::string_view shortcut) {
    shortcut_ = shortcut;
    return *this;
}

MenuItem& MenuItem::set_checked(bool checked) {
    checked_ = checked;
    return *this;
}

MenuItem& MenuItem::destructive() {
    destructive_ = true;
    return *this;
}

Response MenuItem::ui(Ui& ui) {
    const float w = ui.available_width();
    Response r = ui.allocate_response(vec2(w, 36.0f), Sense::Click);
    ui.ctx->focusable(r.id);
    if (Node* n = ui.access(r.id, Role::MenuItem, r.rect)) {
        n->set_label(std::string(label_));
        if (checked_) {
            n->set_selected(true);
        }
    }
    // Press on the menu button, slide, release on an item.
    const Vec2 pointer = ui.ctx->pointer_or(vec2(-1.0f, -1.0f));
    if (r.rect.contains(pointer) && ui.ctx->input.released
        && ui.ctx->input.press_origin != ui.ctx->pointer_or(Vec2::ZERO())
        && ui.opacity > 0.6f
        && (ui.ctx->input.press_origin - ui.ctx->pointer_or(Vec2::ZERO())).length() > 12.0f) {
        r.clicked = true;
    }
    const float h = ui.ctx->animate_bool(r.id, r.hovered, Tuning::SNAP());
    const TextStyle st =
        TextStyle::make(ui.ctx->theme.body_size).with_weight(Weight::Medium);
    auto l = ui.layout_text(label_, st);
    auto s = ui.layout_text(shortcut_, TextStyle::make(ui.ctx->theme.caption_size));
    const Color c = destructive_ ? Color::RED() : ui.surface.text_color();
    const Color fill = ui.surface.fill_color();
    const Color sec = ui.surface.secondary_color();
    if (r.hovered) {
        ui.ctx->cursor = Cursor::Pointer;
    }
    Painter p = ui.painter();
    p.fill(r.rect, 14.0f, fill.fade(h));
    const float cy = r.rect.center().y;
    float x = r.rect.min.x + 12.0f;
    if (icon_) {
        p.icon(vec2(x + 9.0f, cy), 18.0f, *icon_, c);
        x += 30.0f;
    }
    p.text(vec2(x, cy - l->size.y * 0.5f), l, c);
    float rx = r.rect.max.x - 12.0f;
    if (checked_) {
        p.icon(vec2(rx - 8.0f, cy), 16.0f, Icon::Check, c);
        rx -= 24.0f;
    }
    p.text(vec2(rx - s->size.x, cy - s->size.y * 0.5f), s, sec);
    ui.focus_ring(r.id, r.rect, 14.0f);
    return r;
}

MenuButton::MenuButton(std::string_view label)
    : label_(label) {}

MenuButton& MenuButton::set_icon(Icon icon) {
    icon_ = icon;
    return *this;
}

MenuButton& MenuButton::chevron() {
    chevron_ = true;
    return *this;
}

MenuButton& MenuButton::set_menu_width(float width) {
    width_ = width;
    return *this;
}

MenuButton& MenuButton::set_min_width(float width) {
    min_width_ = width;
    return *this;
}

Response MenuButton::show(Ui& ui, const std::function<void(Ui&)>& f) {
    const TextStyle st =
        TextStyle::make(ui.ctx->theme.body_size).with_weight(Weight::Semibold);
    auto l = ui.layout_text(label_, st);
    const float h = ui.ctx->theme.control_height;
    const bool has_text = !label_.empty();
    const float iw = icon_ ? 17.0f : 0.0f;
    const float gap = has_text && icon_ ? 7.0f : 0.0f;
    const float cw = chevron_ ? 18.0f : 0.0f;
    const float w =
        has_text ? std::max(l->size.x + iw + gap + cw + 30.0f, min_width_) : h;
    Response r = ui.allocate_response(vec2(w, h), Sense::Click);
    ui.ctx->focusable(r.id);
    if (r.hovered) {
        ui.ctx->cursor = Cursor::Pointer;
    }
    if (r.clicked && !ui.ctx->popup_open(r.id)) {
        ui.ctx->set_popup(r.id, true);
    }
    const bool open = ui.ctx->popup_open(r.id);
    const Role role = chevron_ ? Role::ComboBox : Role::Button;
    if (Node* n = ui.access(r.id, role, r.rect)) {
        n->set_label(
              has_text ? std::string(label_)
                       : std::string(icon_ ? icon_name(*icon_) : "Menu"))
            .set_expanded(open);
    }
    const float t = popup_progress(*ui.ctx, r.id);
    const PressEffect gel = PressEffect::update(*ui.ctx, r, 1.0f);
    const float fade = 1.0f - popup_presence(t);
    Surface s = ui.surface;
    if (ui.surface.is_glass()) {
        const Color c = s.fill_color();
        ui.painter().fill(
            gel.rect, Corner::capsule(), c.fade(fade * (1.0f + 0.5f * gel.hover)));
    } else {
        Glass g = Glass::make(gel.rect, Corner::capsule(), ui.ctx->theme.regular);
        s = ui.ctx->prepare_glass(r.id, g, true).surface();
        gel.apply(g);
        g.presence = fade;
        ui.painter().glass(g);
    }
    const Color c = s.text_color().fade(fade);
    const float content = l->size.x + iw + gap + cw;
    const float k = gel.scale;
    float x = (min_width_ > 0.0f && has_text) ? gel.rect.min.x + 15.0f
                                              : gel.rect.center().x - content * k * 0.5f;
    const float cy = gel.rect.center().y;
    const Color sec = s.secondary_color().fade(fade);
    Painter p = ui.painter();
    if (icon_) {
        p.icon(vec2(x + iw * k * 0.5f, cy), 17.0f * k, *icon_, c);
        x += (iw + gap) * k;
    }
    if (has_text) {
        p.text_centered(
            Rect::from_center_size(vec2(x + l->size.x * k * 0.5f, cy), l->size), l, c, k);
    }
    if (chevron_) {
        p.icon(vec2(gel.rect.max.x - 18.0f, cy), 15.0f, Icon::ChevronsUpDown, sec);
    }
    ui.focus_ring(r.id, gel.rect, Corner::capsule());
    const Rect anchor = gel.rect;
    const float width = std::max(width_, anchor.width());
    popup(*ui.ctx, r.id, anchor, width, f);
    return r;
}

ComboBox::ComboBox(std::size_t* selected, const std::vector<std::string_view>& options)
    : selected_(selected), options_(options) {}

ComboBox& ComboBox::set_width(float width) {
    width_ = width;
    return *this;
}

bool ComboBox::show(Ui& ui) {
    const std::size_t now =
        options_.empty() ? 0 : std::min(*selected_, options_.size() - 1);
    const std::string_view label = now < options_.size() ? options_[now] : "";
    std::optional<std::size_t> pick;
    MenuButton button(label);
    button.chevron().set_min_width(width_).set_menu_width(width_);
    const Response r = button.show(ui, [&](Ui& menu) {
        for (std::size_t i = 0; i < options_.size(); ++i) {
            MenuItem item(options_[i]);
            item.set_checked(i == now);
            if (menu.add(item).clicked) {
                pick = i;
            }
        }
    });
    if (pick) {
        ui.ctx->set_popup(r.id, false);
        *selected_ = *pick;
        return *pick != now;
    }
    return false;
}

}  // namespace fluido
