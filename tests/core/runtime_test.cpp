#include "game_src/core/entity_state_bridge.hpp"
#include "platform/godot/presentation/runtime.hpp"
#include "platform/godot/presentation/scene_state.hpp"
#include <limits>
#include <stdexcept>

using namespace roadwars;
void require(bool value) {
    if (!value)
        throw std::runtime_error("Core contract failed");
}
using RecordingRenderer = SceneState;
void test_entity_frames() {
    EntityStateBridge bridge;
    const InstanceHandle first{1}, second{2};
    bridge.create(first, {10}, 20);
    bridge.create(second, {10}, 20);
    require(bridge.model(first).mesh.value == bridge.model(second).mesh.value);
    require(bridge.model(second).parent == 20);
    Transform pose;
    bridge.stage(first, pose);
    pose.origin.x = 2;
    bridge.stage(first, pose);
    bridge.stage(second, pose);
    bridge.stage_camera(pose, 60);
    require(bridge.current().transforms.empty());
    bridge.publish();
    require(bridge.current().transforms.size() == 2);
    require(bridge.current().transforms.front().transform.origin.x == 2);
    require(bridge.current().camera->vertical_fov == 60);
    pose.origin.x = 3;
    bridge.stage(first, pose);
    bridge.stage(second, pose);
    bridge.retire(first);
    bridge.publish();
    require(bridge.current().transforms.size() == 1);
    require(bridge.current().transforms.front().entity.value == second.value);
    require(bridge.current().transforms.front().transform.origin.x == 3);
    require(!bridge.current().camera);
}

template <class T>
concept TrianglePayload = requires(T value) {
    value.positions;
    value.indices;
};
static_assert(!TrianglePayload<UiImage>);
void test_retained_scene() {
    SceneState state;
    const std::array<Vec3, 3> p{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}};
    const std::array<std::uint32_t, 3> valid{0, 1, 2}, invalid{0, 1, 3};
    require(!state.define_mesh(p, invalid).value && state.meshes.empty());
    require(!state.define_texture(UINT32_MAX, UINT32_MAX, {}).value);
    const std::array<std::byte, 4> bytes{};
    const auto texture = state.define_texture(1, 1, bytes);
    require(texture.value && state.revise_texture(texture, 0, 0, {}) == Result::invalid_argument);
    const auto material = state.define_material(texture, MaterialSettings{});
    const auto mesh = state.define_surface(p, {}, valid, material);
    require(mesh.value);
    state.open_group("Fixture");
    const auto entity = state.add_entity(mesh);
    state.close_group();
    require(state.entities.at(entity.value).parent && state.groups.size() == 1);
    const auto revision = state.meshes.at(mesh.value).revision;
    require(state.revise_surface(mesh, p, {}, valid, material, {}, {}).value == mesh.value);
    require(state.meshes.size() == 1 && state.meshes.at(mesh.value).revision == revision + 1);
    const auto reserve = state.reserve_particle_pool(10, material, false, true);
    require(reserve.value && state.particle_pools.at(reserve.value).reserved);
    const auto reused = state.define_particle_pool(10, material, false, true);
    require(reused.value == reserve.value && !state.particle_pools.at(reserve.value).reserved);
    const auto second = state.define_particle_pool(10, material, false, true);
    require(second.value != reserve.value);
    UiImage image;
    image.texture = texture;
    image.rect = {10, 20, 30, 40};
    require(state.ui_images(std::span(&image, 1)) == Result::ok);
    require(state.ui.size() == 1 && state.meshes.size() == 1);
    image.texture = {UINT64_MAX};
    require(state.ui_images(std::span(&image, 1)) == Result::invalid_argument &&
            state.ui.size() == 1);
    state.erase_entity(entity);
    require(state.entities.empty() && state.groups.empty());
}
void test_scene_invalidation() {
    SceneState state;
    const std::array<Vec3, 3> p{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}};
    const std::array<std::uint32_t, 3> indices{0, 1, 2};
    const auto mesh = state.define_mesh(p, indices);
    const auto entity = state.add_entity(mesh);
    state.normalize_changes();
    require(state.changed_meshes.ids == std::vector<std::uint64_t>{mesh.value});
    require(state.changed_entities.ids == std::vector<std::uint64_t>{entity.value});
    state.acknowledge_changes();
    const auto appearance = state.entities.at(entity.value).appearance_revision;
    Transform pose;
    pose.origin.x = 1;
    state.set_pose(entity, pose);
    pose.origin.x = 2;
    state.set_pose(entity, pose);
    state.set_visibility(entity, true);
    state.normalize_changes();
    require(state.changed_entities.ids.size() == 1 &&
            state.entities.at(entity.value).pose.origin.x == 2);
    require(state.entities.at(entity.value).appearance_revision == appearance);
    state.acknowledge_changes();
    state.set_pose(entity, pose);
    require(state.changed_entities.ids.empty());
    state.snap_entity(entity);
    state.normalize_changes();
    require(state.changed_entities.ids.size() == 1);
    state.acknowledge_changes();
    state.set_visibility(entity, false);
    require(state.entities.at(entity.value).appearance_revision == appearance + 1);
    const auto* buffer = state.meshes.at(mesh.value).positions.data();
    require(state.revise_surface(mesh, p, {}, indices, {}, {}, {}).value == mesh.value);
    require(state.meshes.at(mesh.value).positions.data() == buffer);
    state.erase_entity(entity);
    state.erase_mesh(mesh);
    state.normalize_changes();
    require(state.changed_entities.ids == std::vector<std::uint64_t>{entity.value});
    require(state.changed_meshes.ids == std::vector<std::uint64_t>{mesh.value});
}
int main() {
    test_entity_frames();
    test_retained_scene();
    test_scene_invalidation();
    RecordingRenderer renderer;
    {
        Runtime runtime(renderer);
        require(runtime.update(0, {}) == Result::unavailable);
        for (int cycle = 0; cycle < 3; ++cycle) {
            require(runtime.start_smoke_scene() == Result::ok);
            require(runtime.start_smoke_scene() == Result::ok);
            require(runtime.update(0.016, {}) == Result::ok);
            require(runtime.update(-1, {}) == Result::invalid_argument);
            require(runtime.update(std::numeric_limits<double>::quiet_NaN(), {}) ==
                    Result::invalid_argument);
            runtime.stop();
            runtime.stop();
            require(renderer.entities.empty() && renderer.meshes.empty());
        }
    }
    require(renderer.camera.origin.z == 3 && renderer.camera_revision == 3);
}
