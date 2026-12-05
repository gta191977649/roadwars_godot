#pragma once

#include "game_src/interfaces/host.hpp"

namespace roadwars {
class ResourceStore;
struct GarageVehicleState;
inline constexpr std::size_t kSeasonProfileSize = 70556;

// These are serialized original vehicle records, not host object memory or pointers.
// All 100 damage-history slots are retained, including slots beyond the active count.
template <std::size_t Words> struct SeasonDamageHistory {
    std::uint32_t count{};
    std::array<std::array<std::uint32_t, Words>, 100> records{};
    bool operator==(const SeasonDamageHistory&) const = default;
};
struct SeasonRacerProfile {
    std::string character;
    std::int32_t cash{25000}, points{};
    std::string paint;
    std::string tire_type{"STREET"}, tire_quality{"POOR"};
    std::string armor_type{"NONE"}, armor_quality{"NONE"};
    std::array<std::string, 3> weapons{{"NONE", "NONE", "NONE"}};
    // Internal health followed by FRONT, RIGHT, REAR, LEFT health.
    std::array<float, 5> health{};
    std::array<std::string, 7> drivetrain;
    SeasonDamageHistory<5> pixel_damage;
    SeasonDamageHistory<17> texture_damage;
    SeasonDamageHistory<6> deformation_damage;
    bool operator==(const SeasonRacerProfile&) const = default;
};
struct SeasonProfile {
    std::string league;
    std::int32_t total_races{}, completed_races{}, player_slot{};
    std::array<SeasonRacerProfile, 6> racers;
    bool operator==(const SeasonProfile&) const = default;
};
// Transactional: malformed input leaves output unchanged. No original asset is written.
Result decode_season_profile(std::span<const std::byte>, SeasonProfile&, std::string& error);
Result encode_season_profile(const SeasonProfile&, std::vector<std::byte>&, std::string& error);
bool valid_season_profile_name(std::string_view name);
Result season_garage_state(ResourceStore&, const SeasonRacerProfile&, GarageVehicleState&,
                           std::string& error);
Result update_season_racer(const GarageVehicleState&, SeasonRacerProfile&, std::string& error);
} // namespace roadwars
