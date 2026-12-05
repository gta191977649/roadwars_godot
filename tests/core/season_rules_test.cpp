#include "game_src/unresolved/season_rules.hpp"
#include "game_src/unresolved/garage_session.hpp"
#include <iostream>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <bit>
#include <algorithm>

using namespace roadwars;
namespace {
void require(bool value, const char* message) {
    if (!value)
        throw std::runtime_error(message);
}
class Memory final : public ResourceReader {
  public:
    std::map<std::string, std::string> files;
    Result read(std::string_view path, std::vector<std::byte>& output) override {
        const auto found = files.find(ResourceStore::canonical(path));
        if (found == files.end())
            return Result::not_found;
        output.clear();
        for (const unsigned char byte : found->second)
            output.push_back(static_cast<std::byte>(byte));
        return Result::ok;
    }
};
class Files final : public ResourceReader {
  public:
    explicit Files(std::filesystem::path value) : root(std::move(value)) {}
    Result read(std::string_view path, std::vector<std::byte>& output) override {
        std::ifstream file(root / std::filesystem::path(path), std::ios::binary | std::ios::ate);
        if (!file)
            return Result::not_found;
        const auto count = file.tellg();
        if (count < 0)
            return Result::invalid_argument;
        output.resize(static_cast<std::size_t>(count));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(output.data()), count);
        return file ? Result::ok : Result::invalid_argument;
    }
    std::filesystem::path root;
};
}
int main(int argc, char** argv) {
    try {
        Memory reader;
        ResourceStore resources(reader);
        reader.files["CHARACTERS/NO BONUS/DATA.INI"] = "[PRICE_SCALARS]\nEXTRAMONEY=0\n";
        reader.files["CHARACTERS/BONUS/DATA.INI"] = "[PRICE_SCALARS]\nEXTRAMONEY=2000\n";
        reader.files["SEASON LEAGUES/TEST/DATA.INI"] =
            "[LEAGUEDATA]\nRACECNT=2\nCOSTTOENTER=100\nCOMPUTER_STARTCASH_SURPLUS=60000\n"
            "[RACES]\nRACE1=RWA SPEEDWAY\nRACE2=RWA SPEEDWAY REVERSE\n"
            "[VICTORYDATA]\n1=25000\n2=20000\n3=15000\n4=10000\n5=8000\n6=7000\n"
            "[SEASONVICTORYDATA]\n1=40000\n2=20000\n3=10000\n4=0\n5=0\n6=0\n"
            "[UNLOCKABLE_CHARACTERS]\nNUM_UNLOCKABLE_CHARACTERS=0\n"
            "[UNLOCKABLE_TRACKS]\nNUM_UNLOCKABLE_TRACKS=0\n"
            "[UNLOCKABLE_WEAPONS]\nNUM_UNLOCKABLE_WEAPONS=0\n";
        SeasonLeagueDefinition league;
        std::string error;
        std::uint32_t cash_seed = 1;
        std::int32_t bonus = -1;
        require(draw_season_bonus_cash(resources, "NO BONUS", cash_seed, bonus, error) == Result::ok &&
                    cash_seed == 1 && bonus == 0, "zero extra money must not consume RNG");
        require(draw_season_bonus_cash(resources, "BONUS", cash_seed, bonus, error) == Result::ok &&
                    cash_seed == 2745024 && bonus == 41, "extra money original CRT seed1 draw");
        require(draw_season_bonus_cash(resources, "BONUS", cash_seed, bonus, error) == Result::ok &&
                    bonus == 467, "extra money original CRT second draw");
        require(load_season_league(resources, "TEST", league, error) == Result::ok, "league load");
        require(league.races.size() == 2 && league.races[0].forwards && !league.races[1].forwards &&
                    league.races[1].track == "RWA SPEEDWAY", "reverse track parsing");
        SeasonProfile profile;
        profile.league = "TEST";
        profile.total_races = 2;
        profile.player_slot = 5;
        for (int i = 0; i < 6; ++i)
            profile.racers[i].character = std::to_string(i);
        SeasonRaceDefinition race;
        require(current_season_race(league, profile, race, error) == Result::ok && race.forwards,
                "first race");
        std::array<SeasonRaceOutcome, 6> result{{
            {5, true, 12}, {0, true, 0}, {1, true, 0}, {2, true, 0}, {3, true, 0}, {4, false, 0}}};
        const auto before = profile;
        result[5].slot = 3;
        require(settle_season_race(league, profile, result, error) != Result::ok && profile == before,
                "duplicate outcome must be transactional");
        result[5].slot = 4;
        require(settle_season_race(league, profile, result, error) == Result::ok, "first result");
        require(profile.player_slot == 0 && profile.racers[0].cash == 50012 &&
                    profile.racers[0].points == 10 && profile.racers[5].points == 0 &&
                    profile.racers[5].cash == 30000, "rank rewards and DNF stipend");
        require(current_season_race(league, profile, race, error) == Result::ok && !race.forwards,
                "next race");
        for (std::size_t i = 0; i < 6; ++i)
            result[i] = {i, true, 0};
        require(settle_season_race(league, profile, result, error) == Result::ok, "final result");
        require(profile.racers[0].points == 20 && profile.completed_races == 2, "accumulated points");
        std::array<std::int32_t, 6> awards{};
        require(current_season_race(league, profile, race, error) != Result::ok, "league complete");
        require(finish_season_league(league, profile, awards, error) == Result::ok &&
                    awards[0] == 40000 && profile.racers[0].cash == 115012, "league prizes");
        require(settle_season_race(league, profile, result, error) != Result::ok, "no ninth race");
        profile.racers[0].points = profile.racers[1].points;
        profile.player_slot = 1;
        const auto first = profile.racers[0].character;
        sort_season_standings(profile);
        require(profile.racers[0].character == first && profile.player_slot == 1, "stable ties");
        require(load_season_league(resources, "../TEST", league, error) != Result::ok,
                "unsafe league path");
        if (argc == 2) {
            Files files(argv[1]);
            ResourceStore installed(files);
            require(installed.open() == Result::ok, "installed archive");
            cash_seed = 1;
            require(draw_season_bonus_cash(installed, "WAINRIGHT", cash_seed, bonus, error) ==
                            Result::ok && bonus == 41,
                    "installed Wainright extra money ability");
            const auto before_no_bonus = cash_seed;
            require(draw_season_bonus_cash(installed, "ANIMAL", cash_seed, bonus, error) ==
                            Result::ok && bonus == 0 && cash_seed == before_no_bonus,
                    "installed zero extra money ability preserves stream");
            {
                SeasonProfile shopping;
                std::uint32_t roster_seed = 1;
                require(initialize_season(installed, shopping, "ANIMAL", "Amateur", roster_seed,
                                           error) == Result::ok, "factory RNG roster");
                require(installed.set_configuration_override(
                            "Cars/Shared/Weapons/Rear/Reactive Mines/Data.ini", "PRICE",
                            "ISAVAILABLE", "1") == Result::ok, "factory test availability");
                SeasonAiPreferences targets;
                for (std::size_t slot = 1; slot < 6; ++slot) {
                    shopping.racers[slot].cash = 10000000;
                    if (slot != 1)
                        shopping.racers[slot].weapons[2] = "Land Mines";
                    GarageVehicleState vehicle;
                    require(season_garage_state(installed, shopping.racers[slot], vehicle, error) ==
                                Result::ok, "factory RNG vehicle");
                    GarageSession garage(installed);
                    require(garage.restore(std::move(vehicle), "RWA SPEEDWAY", error) == Result::ok,
                            "factory RNG garage");
                    auto& target = targets.characters[ResourceStore::canonical(
                        shopping.racers[slot].character)];
                    for (const auto& item : garage.items(GarageCategory::drivetrain)) {
                        const auto available = std::find_if(item.products.begin(), item.products.end(),
                            [](const auto& product) { return product.available; });
                        require(available != item.products.end(), "factory test drivetrain choice");
                        target.drivetrain[ResourceStore::canonical(item.name)] = available->name;
                        if (ResourceStore::canonical(item.name) == "NITROUS BOOST")
                            target.nitrous = available->name;
                    }
                    const auto armor = garage.items(GarageCategory::armor);
                    target.armor = {armor.front().name, armor.front().products.front().name};
                    const auto weapons = garage.items(GarageCategory::weapons);
                    for (std::size_t weapon_slot = 0; weapon_slot < 3; ++weapon_slot) {
                        const auto available = std::find_if(weapons[weapon_slot].products.begin(),
                            weapons[weapon_slot].products.end(),
                            [](const auto& product) { return product.available; });
                        require(available != weapons[weapon_slot].products.end(),
                                "factory test weapon choice");
                        target.weapons[weapon_slot] = available->name;
                    }
                    target.weapons[2] = slot == 1 ? "Reactive Mines" : "Land Mines";
                }
                std::uint32_t constructor_seed = 1, expected_seed = 1;
                std::array<std::uint32_t, 50> atlas{};
                for (auto& frame : atlas)
                    frame = original_random(expected_seed) % 4;
                SeasonFactoryState factories;
                std::uint32_t factory_setup_seed = 1;
                require(ensure_season_factories(installed, shopping, factory_setup_seed, factories,
                                                 error) == Result::ok,
                        "restored tire and existing weapon constructors");
                Configuration globals;
                float effect_scalar{};
                require(globals.load(installed, "Ini/RoadWars.ini") == Result::ok &&
                            globals.number("ROADWARS", "SPECIAL_EFFECTS_SCALAR", effect_scalar) ==
                                Result::ok, "factory test effect scalar");
                std::uint32_t tire_expected_seed = 1;
                for (const auto& racer : shopping.racers) {
                    const auto& cached = factories.characters.at(ResourceStore::canonical(racer.character));
                    require(cached.tires_initialized, "cached tire owner initialized");
                    for (const auto& tire : cached.tires) {
                        require(tire.particles().size() == static_cast<std::size_t>(20.f * effect_scalar),
                                "original tire constructor capacity");
                        for (const auto& particle : tire.particles())
                            require(particle.atlas_frame == original_random(tire_expected_seed) % 4,
                                    "retained tire owns original constructor draw");
                    }
                }
                require(factory_setup_seed == tire_expected_seed,
                        "restored tire construction consumes exact stream");
                require(prepare_season_vehicles(installed, shopping, "RWA SPEEDWAY", constructor_seed,
                                                error, &targets, &factories) == Result::ok,
                        "actual factory purchase preparation");
                require(constructor_seed == expected_seed, "Reactive constructor exact fifty draws");
                const auto& owner = factories.characters.at(ResourceStore::canonical(
                    shopping.racers[1].character));
                for (std::size_t pool = 0; pool < 5; ++pool) {
                    const auto particles = owner.rear_blasts[pool].secondary_particles();
                    require(particles.size() == 10, "actual retained Reactive emitter");
                    for (std::size_t particle = 0; particle < 10; ++particle)
                        require(particles[particle].atlas_frame == atlas[pool * 10 + particle],
                                "retained emitter owns original atlas draw");
                }
                const auto before_cached = constructor_seed;
                require(prepare_season_vehicles(installed, shopping, "RWA SPEEDWAY", constructor_seed,
                                                error, &targets, &factories) == Result::ok &&
                            constructor_seed == before_cached,
                        "existing live weapons do not reconstruct or consume constructor draws");
            }
            for (const auto name : {"Amateur", "Pro", "Extreme"}) {
                require(load_season_league(installed, name, league, error) == Result::ok,
                        "installed league definition");
                require(league.races.size() == 8, "original eight-race league");
                auto state = SeasonProfile{};
                std::uint32_t seed = 1;
                SeasonFactoryState factories;
                require(initialize_season(installed, state, "ANIMAL", "Amateur", seed, error, &factories) ==
                            Result::ok, "installed initial roster");
                state.racers[state.player_slot].cash = 500000;
                require(enter_season_league(installed, league, state, seed, error, &factories) == Result::ok,
                        "installed subsequent league");
                SeasonAiPreferences preferences;
                for (int i = 0; i < 8; ++i) {
                    require(current_season_race(league, state, race, error) == Result::ok &&
                                race.forwards == (i < 4), "installed schedule direction");
                    const auto player = state.racers[state.player_slot];
                    if (prepare_season_vehicles(installed, state, race.track, seed, error,
                                                &preferences, &factories) != Result::ok)
                        throw std::runtime_error("installed AI purchases: " + error);
                    require(state.racers[state.player_slot] == player,
                            "AI preparation must preserve player state");
                    for (std::size_t slot = 0; slot < 6; ++slot)
                        require(state.racers[slot].cash >= 0, "AI cannot overspend cash");
                    for (std::size_t slot = 0; slot < 6; ++slot)
                        result[slot] = {slot, true, 0};
                    require(settle_season_race(league, state, result, error) == Result::ok,
                            "installed race settlement");
                }
                auto& damaged = state.racers[0];
                damaged.cash = 0;
                damaged.health[0] = 1;
                for (std::size_t side = 1; side < damaged.health.size(); ++side)
                    damaged.health[side] = 10;
                const auto armor_before = damaged.health;
                const auto points_before = damaged.points;
                damaged.deformation_damage.count = 2;
                damaged.deformation_damage.records[0] =
                    {std::bit_cast<std::uint32_t>(0.f), std::bit_cast<std::uint32_t>(0.f),
                     std::bit_cast<std::uint32_t>(0.f), std::bit_cast<std::uint32_t>(.1f),
                     std::bit_cast<std::uint32_t>(0.f), std::bit_cast<std::uint32_t>(0.f)};
                damaged.deformation_damage.records[1] = damaged.deformation_damage.records[0];
                damaged.deformation_damage.records[1][0] = std::bit_cast<std::uint32_t>(1.f);
                if (repair_season_internal(installed, state, error) != Result::ok)
                    throw std::runtime_error("installed internal repairs: " + error);
                require(state.racers[0].cash == 0 && state.racers[0].points == points_before &&
                            state.racers[0].health[0] > 1 &&
                            std::equal(state.racers[0].health.begin() + 1,
                                       state.racers[0].health.end(), armor_before.begin() + 1) &&
                            state.racers[0].deformation_damage.count == 1 &&
                            state.racers[0].deformation_damage.records[0][0] ==
                                std::bit_cast<std::uint32_t>(1.f),
                        "free internal repair restores center deformation and preserves armor/cash");
                require(finish_season_league(league, state, awards, error) == Result::ok,
                        "installed league payout");
                require(apply_season_unlocks(installed, league, error) == Result::ok,
                        "installed unlock catalogs");
            }
        }
        std::cout << "Season league parsing, progression, payouts, ties and boundaries passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
