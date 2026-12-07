#pragma once
#include "platform/godot/presentation/scene_state.hpp"
#include <cmath>
namespace roadwars {
inline auto ui_positions(const UiImage& image) {
    const auto& r = image.rect;
    std::array<std::array<float, 2>, 4> p{{{r.x + image.top_offset_x, r.y},
                                           {r.x + r.width + image.top_offset_x, r.y},
                                           {r.x + r.width, r.y + r.height},
                                           {r.x, r.y + r.height}}};
    const float a = image.rotation_degrees * 3.14159265358979323846f / 180;
    for (auto& v : p) {
        float x = v[0] - image.pivot[0], y = v[1] - image.pivot[1];
        v = {image.pivot[0] + x * std::cos(a) - y * std::sin(a),
             image.pivot[1] + x * std::sin(a) + y * std::cos(a)};
    }
    return p;
}
inline auto ui_colors(const UiImage& image) {
    return std::array<std::array<float, 4>, 4>{image.top, image.top, image.bottom, image.bottom};
}
inline auto ui_uv(const UiImage& image) {
    const auto& a = image.atlas;
    return std::array<std::array<float, 2>, 4>{
        {{a[0], a[1]}, {a[2], a[1]}, {a[2], a[3]}, {a[0], a[3]}}};
}
} // namespace roadwars
