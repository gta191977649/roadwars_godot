#include "platform/godot/extension/frame_trace.hpp"
#include "platform/godot/rendering/godot_scene_presentation.hpp"
#include <stdexcept>

namespace roadwars {
void GodotScenePresentation::consume_scene() {
    if (consuming_)
        return;
    consuming_ = true;
    FrameStageTimer timer(FrameStage::scene_sync);
    struct Guard {
        bool& flag;
        ~Guard() { flag = false; }
    } guard{consuming_};
    const auto require = [](bool ok) {
        if (!ok)
            throw std::runtime_error("Native scene cannot realize published presentation state");
    };
    state_.normalize_changes();
    scene_sync_visits_ += state_.changed_textures.ids.size() + state_.changed_materials.ids.size() +
                          state_.changed_meshes.ids.size() + state_.changed_groups.ids.size() +
                          state_.changed_entities.ids.size() + state_.changed_particles.ids.size() +
                          state_.changed_rooms.ids.size();
    // Retirement and realization read final retained values, never replay mutations.
    const auto retire = [&](auto& bindings, const auto& values, const auto& changes, auto release) {
        for (auto id : changes.ids)
            if (!values.contains(id)) {
                if (auto found = bindings.find(id); found != bindings.end()) {
                    release(id, found->second);
                    bindings.erase(found);
                }
            }
    };
    retire(state_particles_, state_.particle_pools, state_.changed_particles,
           [&](auto, auto binding) { destroy_particles({binding.native}); });
    retire(state_entities_, state_.entities, state_.changed_entities, [&](auto id, auto binding) {
        destroy_instance({binding.native});
        state_rooms_.erase(id);
    });
    for (auto it = state_.changed_groups.ids.rbegin(); it != state_.changed_groups.ids.rend(); ++it)
        if (!state_.groups.contains(*it)) {
            if (auto found = state_groups_.find(*it); found != state_groups_.end()) {
                bridge_.retire_group(found->second);
                state_groups_.erase(found);
            }
        }
    retire(state_meshes_, state_.meshes, state_.changed_meshes,
           [&](auto, auto binding) { destroy_mesh({binding.native}); });
    retire(state_materials_, state_.materials, state_.changed_materials,
           [&](auto, auto binding) { destroy_material({binding.native}); });
    retire(state_textures_, state_.textures, state_.changed_textures,
           [&](auto, auto binding) { destroy_texture({binding.native}); });
    if (state_environment_ != state_.environment_revision) {
        configure_scene(state_.environment);
        state_environment_ = state_.environment_revision;
    }
    for (const auto id : state_.changed_textures.ids) {
        const auto found = state_.textures.find(id);
        if (found == state_.textures.end())
            continue;
        const auto& data = found->second;
        auto& binding = state_textures_[id];
        if (!binding.native) {
            binding.native = upload_texture(data.width, data.height, data.bytes).value;
            require(binding.native != 0);
        } else if (binding.revision != data.revision)
            require(update_texture({binding.native}, data.width, data.height, data.bytes) ==
                    Result::ok);
        binding.revision = data.revision;
    }
    for (const auto id : state_.changed_materials.ids) {
        const auto found = state_.materials.find(id);
        if (found == state_.materials.end())
            continue;
        const auto& data = found->second;
        if (state_materials_.contains(id))
            continue;
        const TextureHandle texture{
            data.texture.value ? state_textures_.at(data.texture.value).native : 0};
        auto settings = data.settings;
        if (settings.chrome_map.value)
            settings.chrome_map = {state_textures_.at(settings.chrome_map.value).native};
        if (settings.undamaged_paint.value)
            settings.undamaged_paint = {state_textures_.at(settings.undamaged_paint.value).native};
        const auto native = create_material(texture, settings);
        require(native.value != 0);
        state_materials_[id] = {native.value, 1, 0};
    }
    for (const auto id : state_.changed_meshes.ids) {
        const auto found = state_.meshes.find(id);
        if (found == state_.meshes.end())
            continue;
        const auto& data = found->second;
        auto& binding = state_meshes_[id];
        if (binding.revision == data.revision)
            continue;
        const MaterialHandle material{
            data.material.value ? state_materials_.at(data.material.value).native : 0};
        if (data.indices.empty()) {
            if (!binding.native)
                binding.native = reserve_dynamic_mesh().value;
        } else if (material.value) {
            binding.native =
                write_dynamic_surface({binding.native}, data.positions, data.uv, data.indices,
                                      material, data.normals, data.colors)
                    .value;
        } else {
            binding.native = upload_mesh(data.positions, data.indices, {binding.native}).value;
        }
        require(binding.native != 0);
        binding.revision = data.revision;
    }
    for (const auto id : state_.changed_groups.ids) {
        const auto found = state_.groups.find(id);
        if (found == state_.groups.end())
            continue;
        const auto& data = found->second;
        if (state_groups_.contains(id))
            continue;
        auto* parent = data.parent ? state_groups_.at(data.parent) : bridge_.root();
        auto label = godot::String::utf8(data.name.c_str()).validate_node_name();
        state_groups_[id] =
            bridge_.create_group(label.is_empty() ? godot::String("Model") : label, parent);
    }
    state_snap_entities_.clear();
    for (const auto id : state_.changed_entities.ids) {
        const auto found = state_.entities.find(id);
        if (found == state_.entities.end())
            continue;
        const auto& data = found->second;
        auto& binding = state_entities_[id];
        const MeshHandle mesh{state_meshes_.at(data.mesh.value).native};
        if (!binding.native) {
            binding.native =
                create_instance(mesh, data.parent ? state_groups_.at(data.parent) : nullptr).value;
            require(binding.native != 0);
        } else if (entity_states_.model({binding.native}).mesh.value != mesh.value)
            require(set_instance_mesh({binding.native}, mesh) == Result::ok);
        const InstanceHandle entity{binding.native};
        if (binding.appearance != data.appearance_revision) {
            set_instance_static(entity, data.is_static);
            set_instance_visible(entity, data.visible);
            set_instance_camera_hidden(entity, data.camera_hidden);
            if (data.tint_reserved)
                require(prewarm_instance_color(entity) == Result::ok);
            if (data.tint)
                require(set_instance_vertex_color(entity, *data.tint) == Result::ok);
            binding.appearance = data.appearance_revision;
        }
        if (binding.revision != data.revision) {
            require(update_instance(entity, data.pose) == Result::ok);
            binding.revision = data.revision;
        }
        if (binding.snap != data.snap) {
            state_snap_entities_.push_back(entity);
            binding.snap = data.snap;
        }
    }
    if (!state_snap_entities_.empty()) {
        publish_entity_frame();
        for (auto entity : state_snap_entities_)
            reset_instance_interpolation(entity);
    }
    if (state_sky_ != state_.sky.revision) {
        const auto& mesh = state_.sky.mesh;
        require(configure_sky(mesh.positions, mesh.uv, mesh.indices,
                              {state_materials_.at(mesh.material.value).native}) == Result::ok);
        state_sky_ = state_.sky.revision;
    }
    for (const auto id : state_.changed_rooms.ids) {
        const auto found = state_.rooms.find(id);
        if (found == state_.rooms.end())
            continue;
        const auto& room = found->second;
        if (!state_entities_.contains(id))
            continue;
        const InstanceHandle owner{state_entities_.at(id).native};
        if (!state_rooms_.contains(id)) {
            std::vector<InstanceHandle> parts;
            for (const auto entity : room.parts)
                parts.push_back({state_entities_.at(entity.value).native});
            prepare_garage_lighting(parts, room.focus, room.variant, room.character);
            state_rooms_[id] = false;
        }
        if (state_rooms_.at(id) != room.visible) {
            show_garage_lighting(owner, room.visible);
            state_rooms_[id] = room.visible;
        }
    }
    if (results_room_visible_ != state_.results_room)
        show_results_room(state_.results_room);
    for (const auto id : state_.changed_particles.ids) {
        const auto found = state_.particle_pools.find(id);
        if (found == state_.particle_pools.end())
            continue;
        const auto& data = found->second;
        auto& binding = state_particles_[id];
        if (!binding.native) {
            binding.native =
                create_particles(data.capacity, {state_materials_.at(data.material.value).native},
                                 data.tire, data.lower_atlas)
                    .value;
            require(binding.native != 0);
        }
        if (binding.appearance != (data.reserved ? 2u : 1u)) {
            auto& system = particle_systems_.at(binding.native);
            system.reserved = data.reserved;
            if (data.reserved) {
                // Ask the native particle engine to prepare its empty process buffers at load time.
                // Original emitter motion, lifetime and random streams are not advanced here.
                system.node->request_particles_process(1.f / 60.f);
            }
            system.node->set_emitting(!data.reserved);
            system.node->set_visible(particles_visible_ && !data.reserved &&
                                     system.has_active_particles);
            binding.appearance = data.reserved ? 2u : 1u;
        }
        if (binding.revision != data.revision) {
            require(update_particles({binding.native}, data.slots) == Result::ok);
            binding.revision = data.revision;
        }
    }
    if (state_camera_ != state_.camera_revision) {
        update_camera(state_.camera, state_.camera_fov);
        state_camera_ = state_.camera_revision;
    }
    if (state_lights_ != state_.lights_revision) {
        set_effect_lights(state_.lights);
        state_lights_ = state_.lights_revision;
    }
    if (state_ui_ != state_.ui_revision || ui_resize_pending_) {
        state_ui_images_.assign(state_.ui.begin(), state_.ui.end());
        auto& images = state_ui_images_;
        for (auto& image : images)
            image.texture = {state_textures_.at(image.texture.value).native};
        require(apply_ui_state(images) == Result::ok);
        state_ui_ = state_.ui_revision;
        ui_resize_pending_ = false;
    }
    state_.acknowledge_changes();
}
} // namespace roadwars
