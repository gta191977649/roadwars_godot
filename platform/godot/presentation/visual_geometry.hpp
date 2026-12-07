#pragma once
#include "game_src/unresolved/skeletal_mesh_runtime.hpp"
#include "game_src/unresolved/skid_marks.hpp"
#include "game_src/unresolved/vehicle_damage_visuals.hpp"
namespace roadwars {
std::array<Vec3, 3> particle_triangle(float size);
std::array<std::array<float, 2>, 3> particle_atlas_uv(std::uint32_t frame);
std::array<std::array<float, 2>, 3> tire_particle_atlas_uv(std::uint32_t frame);
std::array<Vec3, 3> particle_geometry(const ParticleShape&);

struct SkidVertex {
    Vec3 position{};
    std::array<float, 2> uv{};
    std::uint32_t color_argb{};
};
struct RenderedSkidStrip {
    std::vector<SkidVertex> vertices;
    std::size_t committed_count{};
    std::uint64_t revision{};
};
RenderedSkidStrip skid_geometry(const SkidStrip&, float half_width);

MeshPart skeletal_geometry(const SkeletalMeshRuntime&);
MeshObject vehicle_damage_geometry(const VehicleDamageVisuals&, std::size_t level);
std::array<MeshObject, 4> vehicle_damage_geometry(const VehicleDamageVisuals&);
} // namespace roadwars
