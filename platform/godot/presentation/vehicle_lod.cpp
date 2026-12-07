#include "platform/godot/presentation/vehicle_lod.hpp"
#include <algorithm>
#include <cmath>
namespace roadwars {
Result select_vehicle_tire_lod(Vec3 object, Vec3 camera, int detail, std::size_t levels,
                               std::size_t& selected) {
    if (select_vehicle_body_lod(object, camera, detail, levels, selected) != Result::ok)
        return Result::invalid_argument;
    const std::array<float, 5> thresholds = detail == 2
        ? std::array<float, 5>{0, 15, 20, 30, 40}
        : std::array<float, 5>{0, 0, 15, 20, 30};
    const auto x = object.x - camera.x, z = object.z - camera.z;
    const auto distance_squared = z * z + x * x;
    selected = 0;
    for (std::size_t i = 1; i < levels; ++i)
        if (thresholds[i] * thresholds[i] <= distance_squared)
            selected = i;
    return Result::ok;
}
Result select_vehicle_body_lod(Vec3 object, Vec3 camera, int detail, std::size_t levels,
                               std::size_t& selected) {
    if (detail < 0 || detail > 2 || levels < 1 || levels > 5 ||
        !std::isfinite(object.x) || !std::isfinite(object.z) ||
        !std::isfinite(camera.x) || !std::isfinite(camera.z))
        return Result::invalid_argument;
    const auto x = object.x - camera.x, z = object.z - camera.z;
    const auto distance_squared = z * z + x * x;
    selected = 0;
    for (std::size_t i = 1; i < levels; ++i) {
        const auto threshold = std::max(0.f, static_cast<float>(static_cast<int>(i) - (2 - detail)) * 40.f);
        if (threshold * threshold <= distance_squared)
            selected = i;
    }
    return Result::ok;
}
}
