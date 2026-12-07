#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace roadwars {
// User-authorized presentation policy, independent of recovered 640x480 geometry.
enum class UiLayout {
    center,
    top_left,
    top_center,
    top_right,
    bottom_left,
    bottom_center,
    bottom_right,
    fill,
    cover,
    framed_background
};

struct UiTransform {
    float scale_x{1}, scale_y{1}, offset_x{}, offset_y{};
    std::array<float, 2> point(float x, float y) const {
        return {offset_x + x * scale_x, offset_y + y * scale_y};
    }
    std::array<float, 2> inverse(float x, float y) const {
        return {(x - offset_x) / scale_x, (y - offset_y) / scale_y};
    }
};

inline bool valid_ui_size(float width, float height) {
    return std::isfinite(width) && std::isfinite(height) && width > 0 && height > 0;
}

inline UiTransform ui_transform(float width, float height, UiLayout layout = UiLayout::center) {
    if (!valid_ui_size(width, height))
        return {};
    if (layout == UiLayout::fill || layout == UiLayout::framed_background)
        return {width / 640, height / 480, 0, 0};
    const float scale = layout == UiLayout::cover ? std::max(width / 640, height / 480)
                                                  : std::min(width / 640, height / 480);
    const float spare_x = width - 640 * scale, spare_y = height - 480 * scale;
    float x = spare_x / 2, y = spare_y / 2;
    switch (layout) {
    case UiLayout::top_left:
        x = 0;
        y = 0;
        break;
    case UiLayout::top_center:
        y = 0;
        break;
    case UiLayout::top_right:
        x = spare_x;
        y = 0;
        break;
    case UiLayout::bottom_left:
        x = 0;
        y = spare_y;
        break;
    case UiLayout::bottom_center:
        y = spare_y;
        break;
    case UiLayout::bottom_right:
        x = spare_x;
        y = spare_y;
        break;
    default:
        break;
    }
    return {scale, scale, x, y};
}
} // namespace roadwars
