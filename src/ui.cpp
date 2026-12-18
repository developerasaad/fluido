#include <fluido/ui.hpp>

#include <algorithm>

namespace fluido {

namespace {

struct SizeMem {
    Vec2 size;
};

}  // namespace

Ui::Ui(Context& ctx_, std::size_t layer_, const Id& id_, const Rect& max)
    : ctx(&ctx_),
      layer(layer_),
      clip(Rect::EVERYTHING()),
      mask(0),
      opacity(1.0f),
      max_rect(max),
      cursor(max.min),
      spacing(ctx_.theme.spacing),
      align(Align::Start),
      enabled(true),
      surface(Surface::content(ctx_.theme.dark)),
      id(id_),
      content_(Rect::from_min_size(max.min, Vec2::ZERO())) {}

Ui Ui::make_sub(const Id& sub_id, const Rect& max, std::optional<float> row_height) {
    Ui sub(*ctx, layer, sub_id, max);
    sub.clip = clip;
    sub.mask = mask;
    sub.opacity = opacity;
    sub.spacing = spacing;
    sub.align = align;
    sub.enabled = enabled;
    sub.surface = surface;
    sub.row_height_ = row_height;
    return sub;
}

Id Ui::next_id() {
    ++auto_;
    return id.with(auto_);
}

float Ui::available_width() const {
    return std::max(max_rect.max.x - cursor.x, 0.0f);
}

float Ui::available_height() const {
    return std::max(max_rect.max.y - cursor.y, 0.0f);
}

Rect Ui::available() const {
    return Rect{cursor, max_rect.max.max(cursor)};
}

Rect Ui::used() const {
    return content_;
}

bool Ui::is_horizontal() const {
    return row_height_.has_value();
}

Rect Ui::allocate(const Vec2& size) {
    const float gap = first_ ? 0.0f : spacing;
    first_ = false;
    Rect r;
    if (!row_height_) {
        cursor.y += gap;
        const float free = std::max(max_rect.width() - size.x, 0.0f);
        float x = max_rect.min.x;
        switch (align) {
            case Align::Start: break;
            case Align::Center: x = max_rect.min.x + free * 0.5f; break;
            case Align::End: x = max_rect.min.x + free; break;
        }
        r = Rect::from_min_size(vec2(x, cursor.y), size);
        cursor.y += size.y;
    } else {
        cursor.x += gap;
        const float y = max_rect.min.y + std::max((*row_height_ - size.y) * 0.5f, 0.0f);
        r = Rect::from_min_size(vec2(cursor.x, y), size);
        cursor.x += size.x;
    }
    content_ = content_.union_with(r);
    // Whole pixels keep edges and text crisp.
    const float p = ctx->pixels_per_point;
    const auto snap = [p](float v) { return std::round(v * p) / p; };
    return Rect{
        vec2(snap(r.min.x), snap(r.min.y)), vec2(snap(r.max.x), snap(r.max.y))};
}

Vec2 Ui::next_pos() const {
    const float gap = first_ ? 0.0f : spacing;
    if (!row_height_) {
        return vec2(max_rect.min.x, cursor.y + gap);
    }
    return vec2(cursor.x + gap, max_rect.min.y);
}

Response Ui::allocate_response(const Vec2& size, Sense sense) {
    const Rect r = allocate(size);
    const Id widget_id = next_id();
    return interact(widget_id, r, sense);
}

Response Ui::interact(const Id& widget_id, const Rect& rect, Sense sense) {
    if (!enabled) {
        Response res = ctx->interact(widget_id, rect, clip, layer, Sense::Hover);
        res.hovered = false;
        return res;
    }
    return ctx->interact(widget_id, rect, clip, layer, sense);
}

Vec2 Ui::scroll_wheel(const Id& scroll_id, const Rect& rect, bool x, bool y) {
    if (!enabled) {
        return Vec2::ZERO();
    }
    const Rect visible = rect.intersect(clip);
    return ctx->scroll_area_axes(scroll_id, visible, layer, x, y);
}

void Ui::reserve(const Vec2& size) {
    content_.max = content_.max.max(max_rect.min + size);
    if (!row_height_) {
        cursor.y = std::max(cursor.y, content_.max.y);
    } else {
        cursor.x = std::max(cursor.x, content_.max.x);
    }
}

void Ui::space(float amount) {
    if (!row_height_) {
        cursor.y += amount;
    } else {
        cursor.x += amount;
    }
    content_.max = content_.max.max(vec2(
        row_height_ ? cursor.x : content_.max.x,
        row_height_ ? content_.max.y : cursor.y));
}

Painter Ui::painter() {
    const Rect c = clip;
    const std::uint32_t m = mask;
    float o = opacity;
    if (!enabled) {
        o *= 0.4f;
    }
    Painter p = ctx->painter(layer, c);
    p.mask = m;
    p.opacity = o;
    return p;
}

std::shared_ptr<const TextLayout> Ui::layout_text(std::string_view text, const TextStyle& style) {
    return ctx->text.layout(text, style);
}

Response Ui::add(Widget& widget) {
    return widget.ui(*this);
}

Node* Ui::access(const Id& node_id, Role role, const Rect& rect) {
    const bool was_enabled = enabled;
    Node* n = ctx->access_node(node_id, role, rect, layer);
    if (!n) {
        return nullptr;
    }
    n->disabled = !was_enabled;
    return n;
}

Vec2 Ui::size_of(const Id& sub_id) {
    if (const auto mem = ctx->try_get<SizeMem>(sub_id)) {
        return mem->size;
    }
    ctx->request_relayout();
    return Vec2::ZERO();
}

void Ui::remember(const Id& sub_id, const Vec2& size) {
    const auto old = ctx->try_get<SizeMem>(sub_id);
    if (!old || (old->size - size).length() > 0.5f) {
        if (old) {
            ctx->request_repaint();
        }
        ctx->set(sub_id, SizeMem{size});
    } else {
        ctx->set(sub_id, SizeMem{old->size});
    }
}

Surface Ui::glass(
    const Id& glass_id,
    const Rect& rect,
    const Corner& corner,
    const Material& material,
    bool adaptive) {
    Glass g = Glass::make(rect, corner, material);
    const Backdrop a = ctx->prepare_glass(glass_id, g, adaptive);
    painter().glass(g);
    return a.surface();
}

Response Ui::text_role(std::string_view text, TextStyle st, const Color& c, Role role) {
    if (!is_horizontal() && !st.wrap) {
        st.wrap = std::max(max_rect.width(), 10.0f);
    }
    auto l = layout_text(text, st);
    const Rect r = allocate(l->size);
    painter().text(r.min, l, c);
    const Id text_id = next_id();
    if (Node* n = access(text_id, role, r)) {
        n->label = std::string(text);
    }
    Response res = Response::idle(text_id, r, ctx->input.pointer);
    res.hovered = !ctx->is_hidden() && ctx->input.pointer && r.contains(*ctx->input.pointer);
    return res;
}

Response Ui::label(std::string_view text) {
    const Color c = surface.text_color();
    return text_role(text, TextStyle::make(ctx->theme.body_size), c, Role::Label);
}

Response Ui::secondary(std::string_view text) {
    const Color c = surface.secondary_color();
    return text_role(text, TextStyle::make(ctx->theme.body_size), c, Role::Label);
}

Response Ui::caption(std::string_view text) {
    const Color c = surface.secondary_color();
    return text_role(text, TextStyle::make(ctx->theme.caption_size), c, Role::Label);
}

Response Ui::strong(std::string_view text) {
    const Color c = surface.text_color();
    return text_role(
        text, TextStyle::make(ctx->theme.body_size).with_weight(Weight::Semibold), c, Role::Label);
}

Response Ui::heading(std::string_view text) {
    const Color c = surface.text_color();
    const TextStyle st =
        TextStyle::make(ctx->theme.title_size).with_weight(Weight::Bold);
    return text_role(text, st, c, Role::Heading);
}

Response Ui::subheading(std::string_view text) {
    const Color c = surface.text_color();
    return text_role(
        text, TextStyle::make(17.0f).with_weight(Weight::Semibold), c, Role::Label);
}

Response Ui::styled_text(std::string_view text, const TextStyle& style, const Color& color) {
    return text_role(text, style, color, Role::Label);
}

void Ui::separator() {
    const Color c = surface.separator_color();
    if (!row_height_) {
        const float w = available_width();
        const Rect r = allocate(vec2(w, 1.0f));
        painter().fill(r, 0.0f, c);
    } else {
        const float h = std::max(*row_height_, 20.0f) * 0.6f;
        const Rect r = allocate(vec2(1.0f, h));
        painter().fill(r, 0.0f, c);
    }
}

void Ui::focus_ring(const Id& ring_id, const Rect& rect, const Corner& corner) {
    if (ctx->shows_focus(ring_id)) {
        const Color c = ctx->theme.accent;
        painter().stroke(rect.expand(3.5f), corner, 2.5f, c.alpha(0.85f));
    }
}

}  // namespace fluido
