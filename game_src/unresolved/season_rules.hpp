#pragma once

#include "game_src/unresolved/season_profile.hpp"
#include "game_src/unresolved/resource_store.hpp"
#include "game_src/unresolved/race_loadout.hpp"
#include "game_src/unresolved/weapon_trails.hpp"

namespace roadwars {
struct SeasonRaceDefinition {
    std::string track;
    bool forwards{true};
};
struct SeasonLeagueDefinition {
    std::string name;
    std::int32_t entry_cost{}, computer_cash_surplus{};
    std::vector<SeasonRaceDefinition> races;
    std::array<std::int32_t, 6> race_prizes{}, league_prizes{};
    std::vector<std::string> unlock_characters, unlock_tracks, unlock_weapons;
};
// Ordered by the final race classification; slot refers to the pre-race profile.
struct SeasonRaceOutcome {
    std::size_t slot{};
    bool completed{};
    std::int32_t bonus_cash{};
};
struct SeasonAiPreference {
    std::string nitrous;
    std::array<std::string, 3> weapons;
    EquipmentSelection armor;
    std::map<std::string, std::string> drivetrain;
};
struct SeasonAiPreferences {
    std::map<std::string, SeasonAiPreference> characters;
};
struct SeasonVehicleFactoryState {
    std::array<TireParticleEmitter, 4> tires;
    bool tires_initialized{};
    std::string rear_weapon;
    std::array<WeaponRearBlastPool, 5> rear_blasts;
};
struct SeasonFactoryState {
    std::map<std::string, SeasonVehicleFactoryState> characters;
};
Result ensure_season_factories(ResourceStore&, SeasonProfile&, std::uint32_t& seed,
                               SeasonFactoryState&, std::string& error);
Result prepare_season_vehicles(ResourceStore&, SeasonProfile&, std::string_view track,
                               std::uint32_t& seed, std::string& error,
                               SeasonAiPreferences* preferences = nullptr,
                               SeasonFactoryState* factories = nullptr);
Result load_season_league(ResourceStore&, std::string_view name, SeasonLeagueDefinition&,
                          std::string& error);
Result initialize_season(ResourceStore&, SeasonProfile&, std::string_view character,
                         std::string_view league, std::uint32_t& seed, std::string& error,
                         SeasonFactoryState* factories = nullptr);
// Starts another league retaining the current player's vehicle and cash.
Result enter_season_league(ResourceStore&, const SeasonLeagueDefinition&, SeasonProfile&,
                           std::uint32_t& seed, std::string& error,
                           SeasonFactoryState* factories = nullptr);
Result current_season_race(const SeasonLeagueDefinition&, const SeasonProfile&,
                           SeasonRaceDefinition&, std::string& error);
Result settle_season_race(const SeasonLeagueDefinition&, SeasonProfile&,
                          const std::array<SeasonRaceOutcome, 6>&, std::string& error);
Result repair_season_internal(ResourceStore&, SeasonProfile&, std::string& error);
// The coordinator invokes this once after the final race and persists its own transition.
Result finish_season_league(const SeasonLeagueDefinition&, SeasonProfile&,
                            std::array<std::int32_t, 6>& awards, std::string& error);
Result apply_season_unlocks(ResourceStore&, const SeasonLeagueDefinition&, std::string& error);
std::int32_t season_rank_points(std::size_t one_based_rank);
Result draw_season_bonus_cash(ResourceStore&, std::string_view character, std::uint32_t& seed,
                              std::int32_t& bonus, std::string& error);
void sort_season_standings(SeasonProfile&);
} // namespace roadwars
