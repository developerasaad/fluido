// Port of widgets/panel.rs: the panel state and its setters. `show` and
// `region` are templates in the header.

#include <fluido/widgets/panel.hpp>

namespace fluido {

Panel::Panel(Id id, const Rect& rect) : id_(Id::make("panel", id.value)), rect_(rect) {}

Panel& Panel::set_corner(const Corner& corner) {
    corner_ = corner;
    return *this;
}

Panel& Panel::set_material(const Material& material) {
    material_ = material;
    return *this;
}

Panel& Panel::set_padding(float padding) {
    pad_ = padding;
    return *this;
}

Panel& Panel::adaptive() {
    adaptive_ = true;
    return *this;
}

Panel& Panel::set_order(Order order) {
    order_ = order;
    return *this;
}

}  // namespace fluido
