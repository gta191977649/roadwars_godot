#include "platform/godot/presentation/visual_geometry.hpp"
#include <cmath>
#include <stdexcept>
namespace roadwars {
std::array<Vec3, 3> particle_triangle(float size) {
    return {{{-0.25f * size, -0.75f * size, 0},
             {-0.25f * size, 0.25f * size, 0},
             {0.75f * size, 0.25f * size, 0}}};
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:005008cc
std::array<std::array<float, 2>, 3> particle_atlas_uv(std::uint32_t frame) {
    constexpr float a = 0.21799999475479126f, b = 0.609000027179718f;
    constexpr float c = 0.39100000262260437f, d = 0.7820000052452087f;
    switch (frame) {
    case 0:
        return {{{0, a}, {0, b}, {c, b}}};
    case 1:
        return {{{c, b}, {c, a}, {0, a}}};
    case 2:
        return {{{c, a}, {c, b}, {d, b}}};
    case 3:
        return {{{d, b}, {d, a}, {c, a}}};
    default:
        throw std::invalid_argument("Unknown original particle atlas frame");
    }
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:005007a1
std::array<std::array<float, 2>, 3> tire_particle_atlas_uv(std::uint32_t frame) {
    constexpr float a = 0.609000027179718f, b = 0.39100000262260437f, c = 0.7820000052452087f;
    switch (frame) {
    case 0:
        return {{{0, a}, {0, 1}, {b, 1}}};
    case 1:
        return {{{b, 1}, {b, a}, {0, a}}};
    case 2:
        return {{{b, a}, {b, 1}, {c, 1}}};
    case 3:
        return {{{c, 1}, {c, a}, {b, a}}};
    default:
        throw std::invalid_argument("Unknown original tire particle atlas frame");
    }
}
std::array<Vec3, 3> particle_geometry(const ParticleShape& shape) {
    return {{{shape.left, shape.bottom, 0}, {shape.left, shape.top, 0},
             {shape.right, shape.top, 0}}};
}

namespace {
Vec3 skid_offset(Vec3 previous, Vec3 current, float half_width) {
    const float x = previous.x - current.x, y = previous.y - current.y, z = previous.z - current.z;
    constexpr float kAngle = 90.0f * .0174555554986f;
    const float c = static_cast<float>(std::cos(static_cast<double>(kAngle)));
    const float s = static_cast<float>(std::sin(static_cast<double>(kAngle)));
    const float rotated_x = x * c + z * s;
    const float rotated_z = z * c - x * s;
    // The imported D3DRMVectorRotate normalizes its RESULT, not only its axis.
    // Its D3DRMVectorNormalize zero-vector fallback is the unit +X vector.
    const float magnitude = static_cast<float>(
        std::sqrt(static_cast<double>(rotated_z) * rotated_z + static_cast<double>(y) * y +
                  static_cast<double>(rotated_x) * rotated_x));
    if (magnitude == 0)
        return {half_width, 0, 0};
    return {rotated_x / magnitude * half_width, 0, rotated_z / magnitude * half_width};
}
Vec3 apply(const std::array<float, 16>& matrix, Vec3 p, bool position) {
    // Preserve original004ef50d product/addition ordering and row-vector serialized matrix.
    const Vec3 result{p.z * matrix[8] + p.y * matrix[4] + p.x * matrix[0],
                      p.z * matrix[9] + p.y * matrix[5] + p.x * matrix[1],
                      p.z * matrix[10] + p.y * matrix[6] + p.x * matrix[2]};
    return position ? Vec3{result.x + matrix[12], result.y + matrix[13], result.z + matrix[14]}
                    : result;
}
}
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004ee7fc
// Recovered direct preorder bone application, not a conventional parent-composed skeleton.
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004ef50d
MeshPart skeletal_geometry(const SkeletalMeshRuntime& source) {
    auto transformed = source.source_mesh();
    for (std::size_t bone = 0; bone < source.bone_count(); ++bone) {
        const auto& matrix = source.bone_matrix(bone);
        for (const auto vertex : source.bone_vertices(bone)) {
            transformed.positions[vertex] = apply(matrix, source.source_mesh().positions[vertex], true);
            transformed.normals[vertex] = apply(matrix, source.source_mesh().normals[vertex], false);
        }
    }
    return transformed;
}
// Vertex-pair portions of the mapped commit/endpoint routines; sampling remains portable.
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e86f0
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004e8928
RenderedSkidStrip skid_geometry(const SkidStrip& state, float half_width) {
    RenderedSkidStrip result;
    result.committed_count = state.committed_count * 2;
    result.revision = state.revision;
    result.vertices.reserve(state.samples.size() * 2);
    for (const auto& sample : state.samples) {
        const auto offset = skid_offset(sample.direction_from, sample.direction_to, half_width);
        const auto p = sample.center;
        result.vertices.push_back({{p.x - offset.x, p.y, p.z - offset.z},
                                    {0, sample.coordinate}, sample.color_argb});
        result.vertices.push_back({{p.x + offset.x, p.y, p.z + offset.z},
                                    {1, sample.coordinate}, sample.color_argb});
    }
    return result;
}
// Display-buffer portion of the original deformation helper; records/contact queries remain portable.
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0042299b
MeshObject vehicle_damage_geometry(const VehicleDamageVisuals& source, std::size_t level) {
    auto mesh = source.body_lod(level);
    if (level < 4)
        for (auto& part : mesh.parts)
            for (auto& vertex : part.positions)
                vertex = deformed_damage_position(vertex, source.deformations());
    return mesh;
}
std::array<MeshObject, 4> vehicle_damage_geometry(const VehicleDamageVisuals& source) {
    return {vehicle_damage_geometry(source, 0), vehicle_damage_geometry(source, 1),
            vehicle_damage_geometry(source, 2), vehicle_damage_geometry(source, 3)};
}
} // namespace roadwars
