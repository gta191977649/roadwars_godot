#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace roadwars {
struct Vec3 {
    float x{}, y{}, z{};
};
struct Transform {
    std::array<Vec3, 3> basis{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    Vec3 origin{};
};
struct InputState {
    float steering{}, throttle{}, brake{};
    bool quit_requested{}, reset_requested{}, handbrake{};
    std::array<bool, 3> weapon_down{}, weapon_requested{};
    bool nitrous_down{}, nitrous_requested{};
    bool current_weapon_down{}, current_weapon_requested{}, cycle_weapon_down{},
        cycle_weapon_requested{};
    bool any_key_down{};
    bool look_back{};
};
enum class Result { ok, invalid_argument, unavailable, not_found };
class ResourceReader {
  public:
    virtual ~ResourceReader() = default;
    virtual Result read(std::string_view path, std::vector<std::byte>& output) = 0;
};
class Logger {
  public:
    virtual ~Logger() = default;
    virtual void log(std::string_view message) = 0;
};
} // namespace roadwars
