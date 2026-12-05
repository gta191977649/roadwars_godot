#pragma once
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <vector>

namespace roadwars {
class CanvasDrawList : public godot::Control {
    GDCLASS(CanvasDrawList, godot::Control)
    struct Triangles {
        godot::PackedInt32Array indices;
        godot::PackedVector2Array positions;
        godot::PackedColorArray colors;
        godot::PackedVector2Array uv;
        godot::Ref<godot::Texture2D> texture;
    };
    std::vector<Triangles> batches_;

  protected:
    static void _bind_methods() {}

  public:
    CanvasDrawList() { set_mouse_filter(MOUSE_FILTER_IGNORE); }
    void clear() {
        batches_.clear();
        queue_redraw();
    }
    void append(const godot::PackedInt32Array& indices, const godot::PackedVector2Array& points,
                const godot::PackedColorArray& colors, const godot::PackedVector2Array& uv,
                const godot::Ref<godot::Texture2D>& texture) {
        batches_.push_back({indices, points, colors, uv, texture});
        queue_redraw();
    }
    void _draw() override {
        auto* server = godot::RenderingServer::get_singleton();
        for (const auto& batch : batches_)
            server->canvas_item_add_triangle_array(get_canvas_item(), batch.indices,
                                                   batch.positions, batch.colors, batch.uv, {}, {},
                                                   batch.texture->get_rid());
    }
};
} // namespace roadwars
