#include "game_src/interfaces/ui_layout.hpp"
#include "platform/godot/presentation/frontend_presentation.hpp"
#include <cassert>
#include <cmath>
#include <limits>

using namespace roadwars;
namespace {
bool near(float a, float b) { return std::abs(a - b) < .002f; }
} // namespace
int main() {
    // Independent expected placements: 1440x1080 content centered in 1920x1080.
    const auto wide = ui_transform(1920, 1080);
    assert(near(wide.scale_x, 2.25f) && near(wide.scale_y, 2.25f));
    assert(near(wide.offset_x, 240) && near(wide.offset_y, 0));
    const auto portrait = ui_transform(480, 960);
    assert(near(portrait.scale_x, .75f) && near(portrait.offset_y, 300));
    const auto left = ui_transform(1920, 1080, UiLayout::bottom_left).point(0, 480);
    const auto right = ui_transform(1920, 1080, UiLayout::bottom_right).point(640, 480);
    assert(near(left[0], 0) && near(left[1], 1080));
    assert(near(right[0], 1920) && near(right[1], 1080));
    const auto top = ui_transform(480, 960, UiLayout::top_center).point(320, 0);
    const auto bottom = ui_transform(480, 960, UiLayout::bottom_center).point(320, 480);
    assert(near(top[0], 240) && near(top[1], 0));
    assert(near(bottom[0], 240) && near(bottom[1], 960));

    for (const auto size : {std::array{640.f, 480.f},
                            {960.f, 540.f},
                            {1280.f, 800.f},
                            {2560.f, 1080.f},
                            {3840.f, 1080.f},
                            {720.f, 720.f},
                            {480.f, 960.f},
                            {100.f, 900.f},
                            {900.f, 100.f},
                            {1.f, 1.f}}) {
        for (const auto mode :
             {UiLayout::center, UiLayout::top_left, UiLayout::top_center, UiLayout::top_right,
              UiLayout::bottom_left, UiLayout::bottom_center, UiLayout::bottom_right}) {
            const auto fit = ui_transform(size[0], size[1], mode);
            const auto a = fit.point(0, 0), b = fit.point(640, 480);
            assert(a[0] >= -.002f && a[1] >= -.002f);
            assert(b[0] <= size[0] + .002f && b[1] <= size[1] + .002f);
            assert(near(fit.scale_x, fit.scale_y));
            for (const auto point : {std::array{110.f, 180.f}, {530.f, 348.f}, {261.f, 257.f}}) {
                const auto pixel = fit.point(point[0], point[1]);
                const auto logical = fit.inverse(pixel[0], pixel[1]);
                assert(near(logical[0], point[0]) && near(logical[1], point[1]));
            }
            // A rotated needle retains perpendicular axes and equal scale.
            const float c = std::cos(.7f), s = std::sin(.7f);
            const float xx = fit.scale_x * c, xy = fit.scale_y * s;
            const float yx = -fit.scale_x * s, yy = fit.scale_y * c;
            assert(near(xx * yx + xy * yy, 0));
            assert(near(std::hypot(xx, xy), std::hypot(yx, yy)));
        }
        const auto cover = ui_transform(size[0], size[1], UiLayout::cover);
        const auto a = cover.point(0, 0), b = cover.point(640, 480);
        assert(a[0] <= .002f && a[1] <= .002f);
        assert(b[0] >= size[0] - .002f && b[1] >= size[1] - .002f);
        const auto fill = ui_transform(size[0], size[1], UiLayout::fill).point(640, 480);
        assert(near(fill[0], size[0]) && near(fill[1], size[1]));
    }
    for (const auto size :
         {std::array{0.f, 480.f}, {-1.f, 480.f}, {640.f, std::numeric_limits<float>::infinity()}}) {
        assert(!valid_ui_size(size[0], size[1]));
        const auto safe = ui_transform(size[0], size[1]).inverse(10, 20);
        assert(std::isfinite(safe[0]) && std::isfinite(safe[1]));
    }
    // Frozen layers retain policies rather than baking the old window's pixels.
    UiImage image;
    image.layout = UiLayout::bottom_right;
    image.rect = {512, 352, 128, 128};
    const auto frozen = capture_frontend_layer(std::span(&image, 1));
    image.layout = UiLayout::fill;
    const auto restored = frontend_images(frozen);
    assert(restored.size() == 1 && restored[0].layout == UiLayout::bottom_right);
    const auto corner = ui_transform(960, 540, restored[0].layout).point(640, 480);
    assert(near(corner[0], 960) && near(corner[1], 540));
}
