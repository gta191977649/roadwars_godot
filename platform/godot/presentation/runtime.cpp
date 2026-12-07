#include "platform/godot/presentation/runtime.hpp"
#include <cmath>

namespace roadwars {
Runtime::~Runtime() { stop(); }
Result Runtime::start_smoke_scene() {
    if (instance_.value != 0) return Result::ok;
    const std::array<Vec3, 3> vertices{{{-1, -1, 0}, {1, -1, 0}, {0, 1, 0}}};
    const std::array<std::uint32_t, 3> indices{{0, 1, 2}};
    mesh_ = state_.define_mesh(vertices, indices);
    if (mesh_.value == 0) return Result::unavailable;
    instance_ = state_.add_entity(mesh_);
    if (instance_.value == 0) { stop(); return Result::unavailable; }
    Transform camera;
    camera.origin.z = 3;
    state_.set_camera(camera, 70);
    return Result::ok;
}
Result Runtime::update(double delta_seconds, const InputState& input) {
    if (!std::isfinite(delta_seconds) || delta_seconds < 0) return Result::invalid_argument;
    if (input.quit_requested) { stop(); return Result::ok; }
    if (instance_.value == 0) return Result::unavailable;
    return state_.set_pose(instance_, Transform{});
}
void Runtime::stop() {
    if (instance_.value != 0) state_.erase_entity(instance_);
    if (mesh_.value != 0) state_.erase_mesh(mesh_);
    instance_ = {};
    mesh_ = {};
}
} // namespace roadwars
