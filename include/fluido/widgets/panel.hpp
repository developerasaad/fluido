// Port of widgets/panel.rs: glass panels and plain regions placed at a
// fixed rectangle.

#pragma once

#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/material.hpp>
#include <fluido/ui.hpp>

#include <functional>

namespace fluido {

/// Glass panel at a fixed place above the content.
class Panel {
  public:
    /// Creates a panel at `rect`.
    Panel(Id id, const Rect& rect);

    /// Sets the corners. The default is a radius of 28.
    Panel& set_corner(const Corner& corner);
    /// Sets the material. The default is the theme's thick glass.
    Panel& set_material(const Material& material);
    /// Sets the space between the edge and the content. The default is 14.
    Panel& set_padding(float padding);
    /// Lets the panel switch between light and dark with what is behind it.
    /// Use it for small panels.
    Panel& adaptive();
    /// Sets the layer order. The default is `Order::Bar`.
    Panel& set_order(Order order);

    /// Shows the panel with the content drawn by `f`.
    template <typename F>
    decltype(auto) show(Context& ctx, F&& f) && {
        rect_ = rect_.snap(ctx.pixels_per_point);
        const std::size_t layer = ctx.layer(id_, order_);
        ctx.interact(id_.with("block"), rect_, Rect::EVERYTHING(), layer, Sense::Hover);
        const Material m = material_ ? *material_ : ctx.theme.thick;
        Glass g = Glass::make(rect_, corner_, m);
        const Backdrop a = ctx.prepare_glass(id_, g, adaptive_);
        ctx.painter(layer, Rect::EVERYTHING()).glass(g);
        Ui ui(ctx, layer, id_, rect_.shrink(pad_));
        ui.surface = a.surface();
        return f(ui);
    }

  private:
    Id id_;
    Rect rect_;
    Corner corner_ = Corner::radius_of(28.0f);
    std::optional<Material> material_;
    float pad_ = 14.0f;
    bool adaptive_ = false;
    Order order_ = Order::Bar;
};

/// Plain region of the window, without a surface of its own.
template <typename F>
decltype(auto) region(Context& ctx, Id id, const Rect& rect, F&& f) {
    const Id region_id = Id::make("region", id.value);
    const std::size_t layer = ctx.layer(region_id, Order::Content);
    Ui ui(ctx, layer, region_id, rect);
    return f(ui);
}

}  // namespace fluido
