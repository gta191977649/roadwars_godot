#include "platform/godot/rendering/godot_scene_presentation.hpp"
#include <godot_cpp/classes/array_occluder3d.hpp>

namespace roadwars {
void GodotScenePresentation::update_native_occluder(InstanceHandle instance) {
    if (const auto found = occluders_.find(instance.value); found != occluders_.end()) {
        memdelete(found->second);
        occluders_.erase(found);
    }
    if (!static_instances_.contains(instance.value))
        return;
    const auto& state = entity_states_.model(instance);
    const auto binding = mesh_materials_.find(state.mesh.value);
    if (binding == mesh_materials_.end())
        return;
    const auto& settings = surface_settings_.at(binding->second);
    // Only unchanged, fully opaque world surfaces can act as conservative blockers.
    // Cutouts, water, particles, moving objects and vehicle meshes never become occluders.
    if (!settings.texture_name.starts_with("Tracks/") || !settings.depth_write ||
        !settings.depth_test || settings.billboard_y || settings.alpha_mode != AlphaMode::opaque ||
        settings.color[3] < 1 || water_materials_.contains(binding->second))
        return;
    const auto& mesh = meshes_.at(state.mesh.value);
    if (!mesh->get_surface_count())
        return;
    const auto arrays = mesh->surface_get_arrays(0);
    const godot::PackedVector3Array vertices = arrays[godot::Mesh::ARRAY_VERTEX];
    const godot::PackedInt32Array indices = arrays[godot::Mesh::ARRAY_INDEX];
    if (vertices.is_empty() || indices.is_empty())
        return;
    godot::Ref<godot::ArrayOccluder3D> resource;
    resource.instantiate();
    resource->set_arrays(vertices, indices);
    auto* node = bridge_.create_node<godot::OccluderInstance3D>("Occluder",
                                                              instances_.at(instance.value));
    node->set_occluder(resource);
    occluders_.emplace(instance.value, node);
}
} // namespace roadwars
