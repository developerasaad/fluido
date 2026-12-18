// Layout. A `Ui` is a region that hands out rectangles to widgets.

#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <tuple>
#include <variant>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include <fluido/accessibility.hpp>
#include <fluido/color.hpp>
#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/id.hpp>
#include <fluido/material.hpp>
#include <fluido/paint.hpp>
#include <fluido/text.hpp>
#include <fluido/theme.hpp>

namespace fluido {

/// How children line up across the direction of a layout.
enum class Align {
    /// At the left, or the top in a row.
    Start,
    /// In the middle.
    Center,
    /// At the right, or the bottom in a row.
    End,
};

class Ui;

namespace detail {
/// Runs a layout callback; void callbacks yield an empty optional so every
/// container can hold the result in a variable.
template <typename F>
auto run_ui(F&& f, Ui& sub);
}  // namespace detail

/// Anything that can be added with `Ui::add`.
struct Widget {
    virtual ~Widget() = default;
    /// Lays out and draws the widget, and returns what happened to it.
    virtual Response ui(class Ui& ui) = 0;
};

/// A region that places widgets one after another and hands each a
/// rectangle.
///
/// A `Ui` stacks widgets vertically unless it was made by
/// `Ui::horizontal`. Widgets are drawn on its layer and clipped to
/// `Ui::clip`.
class Ui {
  public:
    /// The window state.
    Context* ctx;
    /// The layer widgets are drawn on.
    std::size_t layer;
    /// Widgets are only drawn and only react inside this rectangle.
    Rect clip;
    /// Mask applied to everything drawn. 0 is none.
    std::uint32_t mask;
    /// Opacity of everything drawn, from 0 to 1.
    float opacity;
    /// The space this `Ui` may use.
    Rect max_rect;
    /// Where the next widget goes.
    Vec2 cursor;
    /// Gap between widgets, in points.
    float spacing;
    /// How widgets line up across the layout direction.
    Align align;
    /// Widgets react to input. Disabled widgets are drawn faded.
    bool enabled;
    /// What widgets are drawn on. It decides label and fill colors.
    Surface surface;
    /// Id of this `Ui`. Widget ids are derived from it.
    Id id;

    Ui(Context& ctx, std::size_t layer, const Id& id, const Rect& max_rect);

    /// Returns a new id for the next widget, derived from its position in
    /// this layout.
    Id next_id();
    /// Derives an id from this `Ui`'s id and `source`.
    template <typename... Parts>
    Id make_id(const Parts&... parts) const {
        return id.with(parts...);
    }

    /// Returns the width left in this layout.
    float available_width() const;
    /// Returns the height left in this layout.
    float available_height() const;
    /// Returns the space left in this layout.
    Rect available() const;
    /// Returns the space used so far.
    Rect used() const;
    /// Returns `true` in a row.
    bool is_horizontal() const;

    /// Takes space for a widget of `size` and returns where it goes.
    Rect allocate(const Vec2& size);
    /// Returns where the next widget will start.
    Vec2 next_pos() const;

    /// Takes space for a widget of `size` and senses input on it.
    Response allocate_response(const Vec2& size, Sense sense);
    /// Senses input on `rect` without taking space.
    Response interact(const Id& id, const Rect& rect, Sense sense);
    /// Registers `rect` as a scroll area for the wheel on the axes `x` and
    /// `y` and returns the movement it receives. The part outside `clip`
    /// does not take the wheel.
    Vec2 scroll_wheel(const Id& id, const Rect& rect, bool x, bool y);

    /// Runs `f` as usual, but nothing it adds is shown or reacts. See
    /// `Context::hidden`. The widgets still take space in this layout.
    template <typename F>
    auto hidden(F&& f) {
        const auto saved = ctx->enter_hidden();
        auto out = f(*this);
        ctx->leave_hidden(saved);
        return out;
    }

    /// Makes the space used so far at least `size`, measured from the top
    /// left.
    void reserve(const Vec2& size);
    /// Adds an empty gap of `amount` points.
    void space(float amount);
    /// Returns a painter on this `Ui`'s layer, with its clip, mask and
    /// opacity.
    Painter painter();
    /// Lays out `text` in `style`. The result can be painted and measured.
    std::shared_ptr<const TextLayout> layout_text(std::string_view text, const TextStyle& style);
    /// Adds a widget, such as `Button` or `Slider`.
    Response add(Widget& widget);
    /// Describe an element for screen readers. `nullptr` while none is
    /// listening.
    Node* access(const Id& id, Role role, const Rect& rect);
    /// Runs `f` with widgets enabled or disabled.
    template <typename F>
    auto add_enabled(bool enabled, F&& f) {
        const bool old = this->enabled;
        this->enabled = this->enabled && enabled;
        auto out = f(*this);
        this->enabled = old;
        return out;
    }

    // ----- containers -----

    /// Lays out the widgets added in `f` side by side, centered vertically.
    template <typename F>
    auto horizontal(F&& f) {
        return row(Align::Start, std::forward<F>(f));
    }
    /// Like `horizontal`, centered in the available width.
    template <typename F>
    auto horizontal_centered(F&& f) {
        return row(Align::Center, std::forward<F>(f));
    }
    /// Like `horizontal`, pushed to the right edge.
    template <typename F>
    auto horizontal_right(F&& f) {
        return row(Align::End, std::forward<F>(f));
    }
    /// Stacks the widgets added in `f` in a column of `width` points.
    template <typename F>
    auto vertical(float width, F&& f) {
        const Id sub_id = next_id();
        const Vec2 prev = size_of(sub_id);
        const float gap = first_ ? 0.0f : spacing;
        Vec2 start;
        if (row_height_) {
            start = vec2(
                cursor.x + gap,
                max_rect.min.y + ((*row_height_ - prev.y) * 0.5f > 0.0f
                                      ? (*row_height_ - prev.y) * 0.5f
                                      : 0.0f));
        } else {
            start = cursor + vec2(0.0f, gap);
        }
        const Rect max{start, vec2(start.x + width, max_rect.max.y)};
        Ui sub = make_sub(sub_id, max, std::nullopt);
        auto out = detail::run_ui(f, sub);
        const Vec2 used_size = sub.content_.size();
        remember(sub_id, used_size);
        allocate(vec2(width, used_size.y));
        if constexpr (!std::is_void_v<std::invoke_result_t<F, Ui&>>) {
            return *std::move(out);
        }
    }
    /// Stacks the widgets added in `f` in a column at most `max_width`
    /// points wide, centered in the available width. Use it for a readable
    /// column in a wide window; a `ScrollArea` around it keeps its scroll
    /// bar at the edge of the window.
    template <typename F>
    auto with_max_width(float max_width, F&& f) {
        const Id sub_id = next_id();
        const float avail = available_width();
        const float width = std::min(avail, max_width) > 0.0f ? std::min(avail, max_width) : 0.0f;
        const float gap = first_ ? 0.0f : spacing;
        Vec2 start;
        if (row_height_) {
            start = vec2(cursor.x + gap, max_rect.min.y);
        } else {
            start = cursor + vec2((avail - width) * 0.5f, gap);
        }
        const Rect max{start, vec2(start.x + width, max_rect.max.y)};
        Ui sub = make_sub(sub_id, max, std::nullopt);
        auto out = detail::run_ui(f, sub);
        const Vec2 used_size = sub.content_.size();
        const Align saved = align;
        align = Align::Start;
        allocate(vec2(row_height_ ? width : avail, used_size.y));
        align = saved;
        return out;
    }
    /// Stacks the widgets added in `f` in a column as wide as they need,
    /// placed like a single widget. Returns the result of `f` and the
    /// rectangle used.
    template <typename F>
    auto scope(F&& f) {
        const Id sub_id = next_id();
        return scope_id(sub_id, std::forward<F>(f));
    }
    /// Like `scope` with an id of your own, so the state of the widgets
    /// inside follows the content when it moves in the layout. Returns the
    /// result of `f` and the rectangle used; a `f` without a result returns
    /// the rectangle.
    template <typename F>
    auto scope_id(const Id& sub_id, F&& f) {
        const Vec2 prev = size_of(sub_id);
        const float gap = first_ ? 0.0f : spacing;
        Vec2 start;
        if (row_height_) {
            start = vec2(
                cursor.x + gap,
                max_rect.min.y + ((*row_height_ - prev.y) * 0.5f > 0.0f
                                      ? (*row_height_ - prev.y) * 0.5f
                                      : 0.0f));
        } else {
            start = cursor + vec2(0.0f, gap);
        }
        const Rect max{start, max_rect.max.max(start)};
        Ui sub = make_sub(sub_id, max, std::nullopt);
        auto out = detail::run_ui(f, sub);
        const Vec2 used_size = sub.content_.size();
        remember(sub_id, used_size);
        const Align saved = align;
        align = Align::Start;
        const Rect r = allocate(used_size);
        align = saved;
        if constexpr (!std::is_void_v<std::invoke_result_t<F, Ui&>>) {
            return std::make_pair(*std::move(out), r);
        } else {
            return r;
        }
    }
    /// Splits the width into `columns` columns of equal width with `gap`
    /// between them. `f` is called once per column with its index.
    template <typename F>
    void grid(std::size_t columns, float gap, F&& f) {
        const std::size_t n = columns;
        const Id sub_id = next_id();
        const float w = std::max(
            (available_width() - gap * (static_cast<float>(n) - 1.0f)) / static_cast<float>(n),
            1.0f);
        const float g = first_ ? 0.0f : spacing;
        const float top = cursor.y + g;
        const float left = cursor.x;
        float h = 0.0f;
        for (std::size_t i = 0; i < n; ++i) {
            const Vec2 min = vec2(
                left + static_cast<float>(i) * (w + gap), top);
            const Rect max{min, vec2(min.x + w, max_rect.max.y)};
            Ui sub = make_sub(sub_id.with(i), max, std::nullopt);
            f(sub, i);
            h = std::max(h, sub.content_.height());
        }
        allocate(vec2(w * static_cast<float>(n) + gap * (static_cast<float>(n) - 1.0f), h));
    }
    /// Insets the widgets added in `f` by `padding` on each side.
    template <typename F>
    auto padded(const Vec2& padding, F&& f) {
        const Id sub_id = next_id();
        const float gap = (first_ || row_height_) ? 0.0f : spacing;
        const Vec2 start = cursor + vec2(0.0f, gap);
        const Rect max{
            start + padding,
            vec2(max_rect.max.x - padding.x, max_rect.max.y)};
        Ui sub = make_sub(sub_id, max, std::nullopt);
        auto out = detail::run_ui(f, sub);
        const Vec2 used_size = sub.content_.size();
        allocate(vec2(available_width(), used_size.y + padding.y * 2.0f));
        if constexpr (!std::is_void_v<std::invoke_result_t<F, Ui&>>) {
            return *std::move(out);
        }
    }
    /// Lays out the widgets added in `f` in `rect`, without taking space
    /// here.
    template <typename F>
    auto in_rect(std::string_view scope_name, const Rect& rect, F&& f) {
        Ui sub = make_sub(id.with(scope_name), rect, std::nullopt);
        return f(sub);
    }
    /// Like `in_rect`, with an id of your own instead of a name.
    template <typename F>
    auto in_rect_id(const Id& sub_id, const Rect& rect, F&& f) {
        Ui sub = make_sub(id.with(sub_id), rect, std::nullopt);
        return f(sub);
    }
    /// Like `in_rect`, and also returns the size used.
    template <typename F>
    auto in_rect_sized(std::string_view scope_name, const Rect& rect, F&& f) {
        Ui sub = make_sub(id.with(scope_name), rect, std::nullopt);
        auto out = detail::run_ui(f, sub);
        return std::make_pair(std::move(out), sub.content_.size());
    }
    /// Like `in_rect_sized`, with an id of your own instead of a name.
    template <typename F>
    auto in_rect_sized_id(const Id& sub_id, const Rect& rect, F&& f) {
        Ui sub = make_sub(id.with(sub_id), rect, std::nullopt);
        auto out = detail::run_ui(f, sub);
        return std::make_pair(std::move(out), sub.content_.size());
    }
    /// Lays out the widgets added in `f` side by side in `rect`, centered
    /// on its height.
    template <typename F>
    auto row_in_rect(std::string_view scope_name, const Rect& rect, F&& f) {
        Ui sub = make_sub(id.with(scope_name), rect, rect.height());
        return f(sub);
    }
    /// (Internal) row over a fixed rectangle, for widgets that need it.
    template <typename F>
    auto row_sized(const Id& sub_id, const Rect& rect, F&& f) {
        Ui sub = make_sub(sub_id, rect, rect.height());
        auto out = detail::run_ui(f, sub);
        return std::make_pair(std::move(out), sub.content_.size());
    }
    /// Groups the widgets added in `f` on a rounded, nearly opaque card.
    /// Cards are content, not glass: glass belongs on floating controls.
    template <typename F>
    auto card(F&& f) {
        const Id sub_id = next_id();
        const float w = available_width();
        const float gap = (first_ || row_height_) ? 0.0f : spacing;
        const Vec2 start = cursor + vec2(0.0f, gap);
        const float h = size_of(sub_id.with("card")).y;
        const Rect r = Rect::from_min_size(start, vec2(w, h));
        const Color fill = surface.darkness() > 0.5f ? Color::gray(0.13f).alpha(0.88f)
                                                     : Color::white(0.86f);
        painter().fill(r, 20.0f, fill);
        const Rect max{
            start + vec2(18.0f, 16.0f), vec2(start.x + w - 18.0f, max_rect.max.y)};
        Ui sub = make_sub(sub_id, max, std::nullopt);
        auto out = detail::run_ui(f, sub);
        const float used = sub.content_.height() + 32.0f;
        remember(sub_id.with("card"), vec2(w, used));
        allocate(vec2(w, used));
        if constexpr (!std::is_void_v<std::invoke_result_t<F, Ui&>>) {
            return *std::move(out);
        }
    }
    /// Groups the widgets added in `f` on a glass panel that sizes itself
    /// to the content.
    template <typename F>
    auto glass_panel(const Material& material, F&& f) {
        const Id sub_id = next_id();
        const float w = available_width();
        const float gap = (first_ || row_height_) ? 0.0f : spacing;
        const Vec2 start = cursor + vec2(0.0f, gap);
        const float h = size_of(sub_id.with("card")).y;
        const Rect r = Rect::from_min_size(start, vec2(w, h));
        const Surface panel = glass(sub_id, r, Corner::radius_of(24.0f), material, false);
        const Rect max{
            start + vec2(18.0f, 16.0f), vec2(start.x + w - 18.0f, max_rect.max.y)};
        Ui sub = make_sub(sub_id, max, std::nullopt);
        sub.surface = panel;
        auto out = detail::run_ui(f, sub);
        const float used = sub.content_.height() + 32.0f;
        remember(sub_id.with("card"), vec2(w, used));
        allocate(vec2(w, used));
        if constexpr (!std::is_void_v<std::invoke_result_t<F, Ui&>>) {
            return *std::move(out);
        }
    }

    /// Paints an adaptive glass element and returns the surface for
    /// content on it.
    Surface glass(
        const Id& id,
        const Rect& rect,
        const Corner& corner,
        const Material& material,
        bool adaptive);

    // ----- text -----

    /// Adds text in the body size.
    Response label(std::string_view text);
    /// Adds less important text in the body size.
    Response secondary(std::string_view text);
    /// Adds small, less important text.
    Response caption(std::string_view text);
    /// Adds bold text in the body size.
    Response strong(std::string_view text);
    /// Adds a large title.
    Response heading(std::string_view text);
    /// Adds a smaller title.
    Response subheading(std::string_view text);
    /// Adds text in `style` and `color`.
    Response styled_text(std::string_view text, const TextStyle& style, const Color& color);
    /// (Internal) shared text drawing with a role.
    Response text_role(std::string_view text, TextStyle style, const Color& color, Role role);
    /// Adds a thin line across the layout direction.
    void separator();
    /// Draws the keyboard focus ring around `rect` while `id` has focus
    /// from the keyboard.
    void focus_ring(const Id& id, const Rect& rect, const Corner& corner);

    // ----- widgets -----
    // The conveniences of the upstream Ui; the widget classes themselves
    // live in fluido/widgets and offer the full builders.

    /// Adds a glass button. Check `Response::clicked` on the result.
    Response button(std::string_view label);
    /// Adds a button in the accent color, for the main action.
    Response prominent_button(std::string_view label);
    /// Adds a round button with only an icon.
    Response icon_button(Icon icon);
    /// Adds a text link.
    Response link(std::string_view label);
    /// Adds a link that opens `url` when clicked.
    Response hyperlink(std::string_view label, std::string_view url);
    /// Adds a checkbox for `on`.
    Response checkbox(bool* on, std::string_view label);
    /// Adds a radio button that sets `value` to `this_value` when clicked.
    /// Defined in <fluido/widgets/controls.hpp>, next to `Radio`.
    template <typename T>
    Response radio(T* value, const T& this_value, std::string_view label);
    /// Adds a switch with a label.
    Response toggle(bool* on, std::string_view label);
    /// Adds a slider for `value` within `[lo, hi]`.
    Response slider(float* value, float lo, float hi);
    /// Adds a control that sets `selected` to the index of the chosen
    /// label.
    Response segmented(std::size_t* selected, const std::vector<std::string_view>& labels);
    /// Adds a progress bar filled to `value`, from 0 to 1.
    Response progress(float value);
    /// Adds a spinner.
    Response spinner();
    /// Adds an image added with `Context::add_image`.
    Response image(ImageId id, const Vec2& size, const Corner& corner);
    /// Adds a color swatch that opens a picker.
    Response color_picker(Color* color);
    /// Adds a one line text field.
    Response text_edit(std::string* text, std::string_view hint);
    /// Adds a search field with a magnifier icon.
    Response search_field(std::string* text, std::string_view hint);

    // ----- internal -----

    Vec2 size_of(const Id& id);
    void remember(const Id& id, const Vec2& size);

  private:
    template <typename F>
    auto row(Align row_align, F&& f) {
        const Id sub_id = next_id();
        const Vec2 prev = size_of(sub_id);
        const float avail = available_width();
        const float gap = first_ ? 0.0f : spacing;
        const Vec2 start =
            cursor + (row_height_ ? vec2(gap, 0.0f) : vec2(0.0f, gap));
        float x = start.x;
        switch (row_align) {
            case Align::Start: break;
            case Align::Center:
                x += std::max((avail - prev.x) * 0.5f, 0.0f);
                break;
            case Align::End: x += std::max(avail - prev.x, 0.0f); break;
        }
        const float row = prev.y;
        // Nested in another row: center this one too.
        float y = start.y;
        if (row_height_) {
            y = max_rect.min.y
              + std::max((*row_height_ - row) * 0.5f, 0.0f);
        }
        const Rect max{vec2(x, y), vec2(std::max(max_rect.max.x, x), max_rect.max.y)};
        Ui sub = make_sub(sub_id, max, row);
        sub.align = Align::Start;
        auto out = detail::run_ui(f, sub);
        const Vec2 used = sub.content_.size();
        remember(sub_id, used);
        Vec2 taken;
        if (row_align == Align::Start || row_height_) {
            taken = used;
        } else {
            taken = vec2(avail, used.y);
        }
        allocate(taken);
        if constexpr (!std::is_void_v<std::invoke_result_t<F, Ui&>>) {
            return *std::move(out);
        }
    }

    Ui make_sub(const Id& sub_id, const Rect& max, std::optional<float> row_height);

    /// Vertical, or a row of the given height; children are centered in it.
    std::optional<float> row_height_;
    Rect content_;
    std::uint64_t auto_ = 0;
    bool first_ = true;
};


namespace detail {
template <typename F>
auto run_ui(F&& f, Ui& sub) {
    using R = std::invoke_result_t<F, Ui&>;
    if constexpr (std::is_void_v<R>) {
        f(sub);
        return std::optional<std::monostate>{};
    } else {
        return std::optional<R>(f(sub));
    }
}
}  // namespace detail

}  // namespace fluido
