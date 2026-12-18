#include <fluido/geometry.hpp>

namespace fluido {

// Geometry is almost entirely constexpr and inline in the header; the pixel
// snapping helper needs <cmath> and lives here.
Rect Rect::snap(float pixels_per_point) const {
    const auto round = [pixels_per_point](float v) {
        return std::round(v * pixels_per_point) / pixels_per_point;
    };
    return Rect{vec2(round(min.x), round(min.y)), vec2(round(max.x), round(max.y))};
}

}  // namespace fluido
