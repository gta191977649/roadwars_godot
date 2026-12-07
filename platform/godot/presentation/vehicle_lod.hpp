#pragma once
#include "game_src/interfaces/host.hpp"
namespace roadwars {
// Body thresholds established by 0040f06f; selection by 004d3c2c.
Result select_vehicle_body_lod(Vec3 object, Vec3 camera, int detail, std::size_t levels,
                               std::size_t& selected);
Result select_vehicle_tire_lod(Vec3 object, Vec3 camera, int detail, std::size_t levels,
                               std::size_t& selected);
} // namespace roadwars
