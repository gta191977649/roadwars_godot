#pragma once
#include "platform/godot/presentation/scene_state.hpp"
#include <algorithm>
#include <cmath>
#include <godot_cpp/classes/atlas_texture.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/node2d.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/texture_rect.hpp>
#include <optional>

namespace roadwars {
// A persistent native control tree. Inputs describe images; no vertex/index input exists.
class UiControls {
  public:
    explicit UiControls(godot::Node& parent) {
        root_ = memnew(godot::Control);
        root_->set_name("UI");
        root_->set_mouse_filter(godot::Control::MOUSE_FILTER_IGNORE);
        parent.add_child(root_);
        shader_.instantiate();
        shader_->set_code(R"(shader_type canvas_item;
uniform vec4 top_colour : source_color = vec4(1.0);
uniform vec4 bottom_colour : source_color = vec4(1.0);
uniform float item_height = 1.0;
uniform vec2 backdrop_scale = vec2(1.0);
varying float row;
varying vec4 item_colour;
void vertex() { row = VERTEX.y / max(item_height, .001); item_colour = COLOR; }
void fragment() {
    vec2 uv = clamp((UV - vec2(.5)) * backdrop_scale + vec2(.5), vec2(0.0), vec2(1.0));
    COLOR = texture(TEXTURE, uv) * mix(top_colour, bottom_colour, clamp(row,0.0,1.0)) * item_colour;
}
)");
    }
    godot::Control* root() const { return root_; }
    std::size_t item_count() const { return used_; }
    std::uint64_t updates() const { return updates_; }
    template <class Textures>
    Result set_images(std::span<const UiImage> images, const Textures& textures, float width,
                      float height) {
        for (const auto& image : images)
            if (!textures.contains(image.texture.value))
                return Result::invalid_argument;
        prepare_materials(images);
        if (std::any_of(images.begin(), images.end(), [](const auto& image) {
                return image.layout == UiLayout::framed_background;
            }) && backdrop_viewport_ != godot::Vector2(width, height)) {
            if (backdrop_material_.is_null()) {
                backdrop_material_.instantiate();
                backdrop_material_->set_shader(shader_);
            }
            const float scale = std::min(width / 640, height / 480);
            // Keep UI baked into the bitmap isotropic; only edge texels extend outward.
            backdrop_material_->set_shader_parameter(
                "backdrop_scale", godot::Vector2(width / (640 * scale), height / (480 * scale)));
            backdrop_viewport_ = {width, height};
        }
        const auto previous_used = used_;
        used_ = 0;
        for (const auto& image : images) {
            if (used_ == items_.size()) {
                Item item;
                item.placement = memnew(godot::Node2D);
                item.placement->set_name("Element_" + godot::String::num_uint64(used_));
                root_->add_child(item.placement);
                item.image = memnew(godot::TextureRect);
                item.image->set_name("Image");
                item.image->set_mouse_filter(godot::Control::MOUSE_FILTER_IGNORE);
                item.image->set_expand_mode(godot::TextureRect::EXPAND_IGNORE_SIZE);
                item.image->set_stretch_mode(godot::TextureRect::STRETCH_SCALE);
                item.placement->add_child(item.image);
                item.atlas.instantiate();
                item.atlas->set_filter_clip(true);
                item.image->set_flip_v(true);
                item.image->set_texture(item.atlas);
                items_.push_back(item);
            }
            auto& item = items_[used_++];
            const auto& texture = textures.at(image.texture.value);
            const auto texture_size = godot::Vector2(texture->get_width(), texture->get_height());
            const bool first = !item.last;
            const bool texture_changed = item.atlas->get_atlas() != texture;
            const bool region_changed =
                first || item.last->atlas != image.atlas || item.texture_size != texture_size;
            if (first || texture_changed || region_changed || *item.last != image ||
                (item.viewport_size != godot::Vector2(width, height)))
                ++updates_;
            if (texture_changed)
                item.atlas->set_atlas(texture);
            if (region_changed) {
                const auto& uv = image.atlas;
                item.atlas->set_region(godot::Rect2(uv[0] * texture_size.x, uv[3] * texture_size.y,
                                                    (uv[2] - uv[0]) * texture_size.x,
                                                    (uv[1] - uv[3]) * texture_size.y));
            }
            if (first || item.last->rect.width != image.rect.width ||
                item.last->rect.height != image.rect.height)
                item.image->set_size({image.rect.width, image.rect.height});
            godot::Ref<godot::ShaderMaterial> material;
            godot::Color modulation;
            if (image.top == image.bottom)
                modulation = colour(image.top);
            else {
                const auto key = style(image);
                const auto found =
                    std::find_if(materials_.begin(), materials_.end(),
                                 [&](const auto& entry) { return entry.used && entry.key == key; });
                material = found->material;
                modulation =
                    godot::Color(1, 1, 1, image.top[3] == image.bottom[3] ? image.top[3] : 1);
            }
            if (image.layout == UiLayout::framed_background)
                material = backdrop_material_;
            if (item.material != material) {
                item.image->set_material(material);
                item.material = material;
            }
            if (first || item.modulation != modulation)
                item.image->set_self_modulate(modulation);
            item.modulation = modulation;
            const bool layout_changed = first || item.last->rect != image.rect ||
                                        item.last->rotation_degrees != image.rotation_degrees ||
                                        item.last->pivot != image.pivot ||
                                        item.last->top_offset_x != image.top_offset_x ||
                                        item.last->layout != image.layout ||
                                        (item.viewport_size != godot::Vector2(width, height));
            if (layout_changed) {
                const float angle = image.rotation_degrees * 3.14159265358979323846f / 180;
                godot::Transform2D pose(angle, godot::Vector2());
                pose[2] = godot::Vector2(image.pivot[0], image.pivot[1]) +
                          pose.basis_xform(
                              godot::Vector2(image.rect.x - image.pivot[0] + image.top_offset_x,
                                             image.rect.y - image.pivot[1]));
                pose[1] = pose.basis_xform(godot::Vector2(
                    image.rect.height ? -image.top_offset_x / image.rect.height : 0, 1));
                const auto layout = ui_transform(width, height, image.layout);
                godot::Transform2D fit;
                fit[0] = {layout.scale_x, 0};
                fit[1] = {0, layout.scale_y};
                fit[2] = {layout.offset_x, layout.offset_y};
                pose = fit * pose;
                item.placement->set_transform(pose);
                item.placement->set_visible(image.rect.width > 0 && image.rect.height > 0);
            }
            item.last = image;
            item.texture_size = texture_size;
            item.viewport_size = {width, height};
        }
        for (auto i = used_; i < previous_used; ++i) {
            items_[i].placement->hide();
            items_[i].atlas->set_atlas({});
            items_[i].last.reset();
        }
        return Result::ok;
    }
    std::array<godot::Vector2, 4> pixels(std::size_t index) const {
        const auto& item = items_.at(index);
        const auto size = item.image->get_size();
        const auto pose = item.placement->get_global_transform_with_canvas();
        return {pose.xform({0, 0}), pose.xform({size.x, 0}), pose.xform(size),
                pose.xform({0, size.y})};
    }

  private:
    using Style = std::array<float, 9>;
    struct SharedMaterial {
        Style key{};
        godot::Ref<godot::ShaderMaterial> material;
        bool used{};
    };
    static godot::Color colour(const std::array<float, 4>& c) { return {c[0], c[1], c[2], c[3]}; }
    static Style style(const UiImage& image) {
        auto top = image.top, bottom = image.bottom;
        if (top[3] == bottom[3])
            top[3] = bottom[3] = 1;
        return {top[0],    top[1],    top[2],    top[3],           bottom[0],
                bottom[1], bottom[2], bottom[3], image.rect.height};
    }
    void prepare_materials(std::span<const UiImage> images) {
        desired_.clear();
        for (const auto& image : images)
            if (image.top != image.bottom) {
                const auto key = style(image);
                if (std::find(desired_.begin(), desired_.end(), key) == desired_.end())
                    desired_.push_back(key);
            }
        for (auto& entry : materials_)
            entry.used = std::find(desired_.begin(), desired_.end(), entry.key) != desired_.end();
        for (const auto& key : desired_) {
            if (std::any_of(materials_.begin(), materials_.end(),
                            [&](const auto& entry) { return entry.used && entry.key == key; }))
                continue;
            auto found = std::find_if(materials_.begin(), materials_.end(),
                                      [](const auto& entry) { return !entry.used; });
            if (found == materials_.end()) {
                materials_.emplace_back();
                found = std::prev(materials_.end());
                found->material.instantiate();
                found->material->set_shader(shader_);
            }
            found->key = key;
            found->used = true;
            found->material->set_shader_parameter("top_colour",
                                                  godot::Color(key[0], key[1], key[2], key[3]));
            found->material->set_shader_parameter("bottom_colour",
                                                  godot::Color(key[4], key[5], key[6], key[7]));
            found->material->set_shader_parameter("item_height", key[8]);
        }
    }
    std::vector<SharedMaterial> materials_;
    std::vector<Style> desired_;
    struct Item {
        godot::Node2D* placement{};
        godot::TextureRect* image{};
        godot::Ref<godot::AtlasTexture> atlas;
        godot::Ref<godot::ShaderMaterial> material;
        std::optional<UiImage> last;
        godot::Vector2 texture_size, viewport_size;
        godot::Color modulation;
    };
    godot::Control* root_{};
    godot::Ref<godot::Shader> shader_;
    godot::Ref<godot::ShaderMaterial> backdrop_material_;
    godot::Vector2 backdrop_viewport_;
    std::vector<Item> items_;
    std::size_t used_{};
    std::uint64_t updates_{};
};
} // namespace roadwars
