#include "game_src/unresolved/season_rules.hpp"
#include "game_src/unresolved/race_loadout.hpp"
#include "game_src/unresolved/garage_session.hpp"
#include "game_src/unresolved/weapon_runtime.hpp"
#include <memory>
#include <algorithm>
#include <charconv>
#include <limits>
#include <numeric>

namespace roadwars {
namespace {
bool safe_name(std::string_view value) {
    return !value.empty() && value.size() < 32 && value.find_first_of("/\\:\r\n") ==
               std::string_view::npos && value != "." && value != "..";
}
bool integer(const Configuration& config, std::string_view section, std::string_view key,
             std::int32_t& output) {
    const auto text = config.value(section, key);
    const auto result = std::from_chars(text.data(), text.data() + text.size(), output);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}
bool add(std::int32_t& target, std::int32_t value) {
    const auto sum = static_cast<std::int64_t>(target) + value;
    if (sum < 0 || sum > std::numeric_limits<std::int32_t>::max())
        return false;
    target = static_cast<std::int32_t>(sum);
    return true;
}
bool valid_progress(const SeasonLeagueDefinition& league, const SeasonProfile& profile) {
    return profile.player_slot >= 0 && profile.player_slot < 6 &&
           ResourceStore::canonical(profile.league) == ResourceStore::canonical(league.name) &&
           profile.total_races == static_cast<std::int32_t>(league.races.size()) &&
           profile.completed_races >= 0 && profile.completed_races <= profile.total_races;
}
Result new_racer(ResourceStore& resources, std::string_view name, SeasonRacerProfile& output,
                 std::string& error) {
    if (!safe_name(name))
        return Result::invalid_argument;
    SeasonRacerProfile racer;
    racer.character = name;
    Configuration character, vehicle;
    std::string vehicle_name;
    if (character.load(resources, "Characters/" + racer.character + "/Data.ini") != Result::ok ||
        !safe_name(vehicle_name = character.value("INFO", "VEHICLE")) ||
        vehicle.load(resources, "Cars/" + vehicle_name + "/Data/Data.ini") != Result::ok) {
        error = "Season character vehicle data unavailable";
        return Result::unavailable;
    }
    constexpr std::array<std::string_view, 5> keys{
        "INTERNALHP", "FRONTHP", "RIGHTHP", "REARHP", "LEFTHP"};
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (vehicle.number("DAMAGE", keys[i], racer.health[i]) != Result::ok ||
            racer.health[i] <= 0) {
            error = "Season vehicle health data unavailable";
            return Result::unavailable;
        }
    racer.drivetrain.fill("NONE");
    output = std::move(racer);
    return Result::ok;
}
Result effect_scalar(ResourceStore& resources, float& scalar, std::string& error) {
    Configuration config;
    if (config.load(resources, "Ini/RoadWars.ini") != Result::ok ||
        config.number("ROADWARS", "SPECIAL_EFFECTS_SCALAR", scalar) != Result::ok || scalar < 0) {
        error = "Original season vehicle effect scalar unavailable";
        return Result::unavailable;
    }
    return Result::ok;
}
Result construct_rear(SeasonVehicleFactoryState& owner, std::string_view weapon,
                       std::uint32_t& seed) {
    owner.rear_weapon = ResourceStore::canonical(weapon);
    owner.rear_blasts = {};
    const auto* descriptor = find_weapon_descriptor(weapon);
    if (descriptor && (descriptor->name == "Grenades" || descriptor->name == "Land Mines" ||
                       descriptor->name == "Reactive Mines" || descriptor->name == "Arachnoids")) {
        ParticleRandom random([&] { return original_random(seed); });
        for (auto& pool : owner.rear_blasts)
            if (pool.configure(descriptor->name, random) != Result::ok)
                return Result::unavailable;
    }
    return Result::ok;
}
Result construct_tires(SeasonVehicleFactoryState& owner, float scalar, std::uint32_t& seed) {
    if (owner.tires_initialized)
        return Result::ok;
    ParticleRandom random([&] { return original_random(seed); });
    for (auto& tire : owner.tires)
        if (tire.configure(scalar, random) != Result::ok)
            return Result::unavailable;
    owner.tires_initialized = true;
    return Result::ok;
}
} // namespace

Result ensure_season_factories(ResourceStore& resources, SeasonProfile& profile,
                               std::uint32_t& seed, SeasonFactoryState& factories,
                               std::string& error) {
    auto next = factories;
    auto state = seed;
    float scalar{};
    if (effect_scalar(resources, scalar, error) != Result::ok)
        return Result::unavailable;
    for (const auto& racer : profile.racers) {
        auto& owner = next.characters[ResourceStore::canonical(racer.character)];
        if (construct_tires(owner, scalar, state) != Result::ok)
            return Result::unavailable;
        if (owner.rear_weapon != ResourceStore::canonical(racer.weapons[2]) &&
            construct_rear(owner, racer.weapons[2], state) != Result::ok)
            return Result::unavailable;
    }
    factories = std::move(next);
    seed = state;
    return Result::ok;
}

// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a24ea
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a236b
Result load_season_league(ResourceStore& resources, std::string_view name,
                          SeasonLeagueDefinition& output, std::string& error) {
    if (!safe_name(name))
        return Result::invalid_argument;
    Configuration config;
    if (config.load(resources, "Season Leagues/" + std::string(name) + "/Data.ini") != Result::ok) {
        error = "Season league configuration unavailable";
        return Result::unavailable;
    }
    SeasonLeagueDefinition league;
    league.name = name;
    std::int32_t count{};
    if (!integer(config, "LEAGUEDATA", "RACECNT", count) || count < 1 || count > 100 ||
        !integer(config, "LEAGUEDATA", "COSTTOENTER", league.entry_cost) || league.entry_cost < 0 ||
        !integer(config, "LEAGUEDATA", "COMPUTER_STARTCASH_SURPLUS", league.computer_cash_surplus) ||
        league.computer_cash_surplus < 0) {
        error = "Invalid season league data";
        return Result::invalid_argument;
    }
    for (int i = 1; i <= count; ++i) {
        SeasonRaceDefinition race{config.value("RACES", "RACE" + std::to_string(i)), true};
        constexpr std::string_view suffix = " REVERSE";
        if (race.track.ends_with(suffix)) {
            race.forwards = false;
            race.track.resize(race.track.size() - suffix.size());
        }
        if (!safe_name(race.track)) {
            error = "Invalid season race track";
            return Result::invalid_argument;
        }
        league.races.push_back(std::move(race));
    }
    for (int i = 0; i < 6; ++i)
        if (!integer(config, "VICTORYDATA", std::to_string(i + 1), league.race_prizes[i]) ||
            !integer(config, "SEASONVICTORYDATA", std::to_string(i + 1), league.league_prizes[i]) ||
            league.race_prizes[i] < 0 || league.league_prizes[i] < 0)
            return Result::invalid_argument;
    const std::array<std::pair<std::string_view, std::vector<std::string>*>, 3> lists{{
        {"CHARACTERS", &league.unlock_characters}, {"TRACKS", &league.unlock_tracks},
        {"WEAPONS", &league.unlock_weapons}}};
    for (const auto& [kind, values] : lists) {
        const auto section = "UNLOCKABLE_" + std::string(kind);
        if (!integer(config, section, "NUM_" + section, count) || count < 0 || count > 20)
            return Result::invalid_argument;
        for (int i = 1; i <= count; ++i) {
            auto value = config.value(section, std::to_string(i));
            if (!safe_name(value))
                return Result::invalid_argument;
            values->push_back(std::move(value));
        }
    }
    output = std::move(league);
    return Result::ok;
}

// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a1a71
Result enter_season_league(ResourceStore& resources, const SeasonLeagueDefinition& league,
                           SeasonProfile& profile, std::uint32_t& seed, std::string& error,
                           SeasonFactoryState* factories) {
    if (profile.player_slot < 0 || profile.player_slot >= 6 || league.races.empty())
        return Result::invalid_argument;
    auto player = profile.racers[profile.player_slot];
    if (player.cash < league.entry_cost) {
        error = "Not enough cash to enter the season league";
        return Result::unavailable;
    }
    Configuration choices;
    std::int32_t count{};
    if (choices.load(resources, "Screens/SelectCharacter/Data.ini") != Result::ok ||
        !integer(choices, "INFO", "NUMSELECTIONS", count) || count < 6 || count > 256)
        return Result::unavailable;
    std::vector<std::string> available;
    for (int i = 0; i < count; ++i) {
        const auto section = "SELECTION" + std::to_string(i);
        std::int32_t enabled{};
        if (!integer(choices, section, "ISAVAILABLE", enabled))
            return Result::invalid_argument;
        auto name = choices.value(section, "VALUE");
        if (enabled && ResourceStore::canonical(name) != ResourceStore::canonical(player.character))
            available.push_back(std::move(name));
    }
    SeasonProfile next;
    next.league = league.name;
    next.total_races = static_cast<std::int32_t>(league.races.size());
    player.cash -= league.entry_cost;
    player.points = 0;
    next.racers[0] = std::move(player);
    std::size_t slot = 1;
    for (const auto& name : league.unlock_characters) {
        const auto equal = [&](const std::string& value) {
            return ResourceStore::canonical(value) == ResourceStore::canonical(name);
        };
        if (std::find_if(available.begin(), available.end(), equal) == available.end() &&
            ResourceStore::canonical(name) != ResourceStore::canonical(next.racers[0].character)) {
            if (slot >= 6 || new_racer(resources, name, next.racers[slot++], error) != Result::ok)
                return Result::unavailable;
        }
    }
    auto random_state = seed;
    while (slot < 6) {
        if (available.empty()) {
            error = "Insufficient available season opponents";
            return Result::unavailable;
        }
        const auto index = original_random(random_state) % available.size();
        if (new_racer(resources, available[index], next.racers[slot++], error) != Result::ok)
            return Result::unavailable;
        available.erase(available.begin() + static_cast<std::ptrdiff_t>(index));
    }
    SeasonFactoryState owners;
    if (factories) {
        const auto found = factories->characters.find(ResourceStore::canonical(next.racers[0].character));
        if (found != factories->characters.end())
            owners.characters.emplace(found->first, found->second);
    }
    float scalar{};
    if (effect_scalar(resources, scalar, error) != Result::ok)
        return Result::unavailable;
    auto& player_factory = owners.characters[ResourceStore::canonical(next.racers[0].character)];
    if (construct_tires(player_factory, scalar, random_state) != Result::ok ||
        (player_factory.rear_weapon != ResourceStore::canonical(next.racers[0].weapons[2]) &&
         construct_rear(player_factory, next.racers[0].weapons[2], random_state) != Result::ok))
        return Result::unavailable;
    for (std::size_t i = 1; i < 6; ++i) {
        if (!add(next.racers[i].cash, league.computer_cash_surplus))
            return Result::invalid_argument;
        auto& owner = owners.characters[ResourceStore::canonical(next.racers[i].character)];
        if (construct_tires(owner, scalar, random_state) != Result::ok ||
            construct_rear(owner, next.racers[i].weapons[2], random_state) != Result::ok)
            return Result::unavailable;
        next.racers[i].paint = "Paint Job " + std::to_string(original_random(random_state) % 6 + 1);
    }
    if (factories)
        *factories = std::move(owners);
    seed = random_state;
    profile = std::move(next);
    return Result::ok;
}
Result initialize_season(ResourceStore& resources, SeasonProfile& profile,
                         std::string_view character, std::string_view league_name,
                         std::uint32_t& seed, std::string& error, SeasonFactoryState* factories) {
    SeasonProfile next;
    SeasonLeagueDefinition league;
    if (load_season_league(resources, league_name, league, error) != Result::ok ||
        new_racer(resources, character, next.racers[0], error) != Result::ok)
        return Result::unavailable;
    if (enter_season_league(resources, league, next, seed, error, factories) != Result::ok)
        return Result::unavailable;
    profile = std::move(next);
    return Result::ok;
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a24cd
Result current_season_race(const SeasonLeagueDefinition& league, const SeasonProfile& profile,
                           SeasonRaceDefinition& output, std::string& error) {
    if (!valid_progress(league, profile))
        return Result::invalid_argument;
    if (profile.completed_races == profile.total_races) {
        error = "Season league is complete";
        return Result::unavailable;
    }
    output = league.races[profile.completed_races];
    return Result::ok;
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a0fdf
std::int32_t season_rank_points(std::size_t rank) {
    constexpr std::array<std::int32_t, 5> points{10, 8, 6, 4, 2};
    return rank >= 1 && rank <= 5 ? points[rank - 1] : 1;
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0040d2b0
Result draw_season_bonus_cash(ResourceStore& resources, std::string_view character,
                              std::uint32_t& seed, std::int32_t& bonus, std::string& error) {
    if (!safe_name(character))
        return Result::invalid_argument;
    Configuration config;
    std::int32_t extra_money{};
    if (config.load(resources, "Characters/" + std::string(character) + "/Data.ini") != Result::ok ||
        !integer(config, "PRICE_SCALARS", "EXTRAMONEY", extra_money) || extra_money < 0) {
        error = "Original character extra money ability unavailable";
        return Result::unavailable;
    }
    bonus = extra_money ? static_cast<std::int32_t>(original_random(seed) % extra_money) : 0;
    return Result::ok;
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a291f
void sort_season_standings(SeasonProfile& profile) {
    std::array<std::size_t, 6> order{0, 1, 2, 3, 4, 5};
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) {
        return profile.racers[a].points > profile.racers[b].points;
    });
    auto previous = profile.racers;
    const auto player = profile.player_slot;
    for (std::size_t i = 0; i < 6; ++i) {
        profile.racers[i] = std::move(previous[order[i]]);
        if (order[i] == static_cast<std::size_t>(player))
            profile.player_slot = static_cast<std::int32_t>(i);
    }
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a1115
Result settle_season_race(const SeasonLeagueDefinition& league, SeasonProfile& profile,
                          const std::array<SeasonRaceOutcome, 6>& outcomes, std::string& error) {
    if (!valid_progress(league, profile) || profile.completed_races == profile.total_races)
        return Result::invalid_argument;
    auto next = profile;
    std::array<bool, 6> seen{};
    for (std::size_t rank = 0; rank < 6; ++rank) {
        const auto& result = outcomes[rank];
        if (result.slot >= 6 || seen[result.slot] || result.bonus_cash < 0)
            return Result::invalid_argument;
        seen[result.slot] = true;
        auto& racer = next.racers[result.slot];
        if (!add(racer.points, result.completed ? season_rank_points(rank + 1) : 0) ||
            !add(racer.cash, result.completed ? league.race_prizes[rank] : 5000) ||
            !add(racer.cash, result.bonus_cash)) {
            error = "Season reward exceeds the supported cash or points range";
            return Result::invalid_argument;
        }
    }
    ++next.completed_races;
    sort_season_standings(next);
    profile = std::move(next);
    return Result::ok;
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a10a5
Result finish_season_league(const SeasonLeagueDefinition& league, SeasonProfile& profile,
                            std::array<std::int32_t, 6>& awards, std::string& error) {
    if (!valid_progress(league, profile) || profile.completed_races != profile.total_races) {
        error = "Season league has unfinished races";
        return Result::invalid_argument;
    }
    auto next = profile;
    for (std::size_t i = 0; i < 6; ++i)
        if (!add(next.racers[i].cash, league.league_prizes[i]))
            return Result::invalid_argument;
    awards = league.league_prizes;
    profile = std::move(next);
    return Result::ok;
}
Result repair_season_internal(ResourceStore& resources, SeasonProfile& profile, std::string& error) {
    SeasonLeagueDefinition league;
    if (load_season_league(resources, profile.league, league, error) != Result::ok ||
        !valid_progress(league, profile))
        return Result::invalid_argument;
    auto next = profile;
    for (auto& racer : next.racers) {
        GarageVehicleState state;
        if (season_garage_state(resources, racer, state, error) != Result::ok)
            return Result::unavailable;
        state.condition.internal_hp +=
            state.condition.maximum_internal_hp - state.condition.internal_hp;
        if (state.visuals) {
            VehicleDamageVisuals visuals;
            if (visuals.load(resources, state.vehicle, state.loadout.paint_job, error) != Result::ok ||
                visuals.restore_state(*state.visuals) != Result::ok ||
                visuals.repair(VehicleRepairRegion::internal, 1, state.body_width,
                               state.body_length) != Result::ok) {
                error = "Original free internal visual repair failed";
                return Result::unavailable;
            }
            state.visuals = visuals.capture_state();
        }
        if (update_season_racer(state, racer, error) != Result::ok)
            return Result::unavailable;
    }
    profile = std::move(next);
    return Result::ok;
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004a14c7
Result apply_season_unlocks(ResourceStore& resources, const SeasonLeagueDefinition& league,
                            std::string& error) {
    const auto unlock = [&](std::string_view path, const std::vector<std::string>& names) {
        Configuration config;
        std::int32_t count{};
        if (config.load(resources, path) != Result::ok ||
            !integer(config, "INFO", "NUMSELECTIONS", count) || count < 0 || count > 256)
            return Result::unavailable;
        for (int i = 0; i < count; ++i) {
            const auto section = "SELECTION" + std::to_string(i);
            const auto value = ResourceStore::canonical(config.value(section, "VALUE"));
            for (const auto& name : names)
                if (value == ResourceStore::canonical(name) &&
                    resources.set_configuration_override(path, section, "ISAVAILABLE", "1") !=
                        Result::ok)
                    return Result::invalid_argument;
        }
        return Result::ok;
    };
    if (unlock("Screens/SelectCharacter/Data.ini", league.unlock_characters) != Result::ok ||
        unlock("Screens/SelectTrack/Data.ini", league.unlock_tracks) != Result::ok) {
        error = "Season unlock catalog unavailable";
        return Result::unavailable;
    }
    for (const auto& name : league.unlock_weapons) {
        bool found{};
        for (const auto slot : {"Front", "Side", "Rear"}) {
            const auto path = "Cars/Shared/Weapons/" + std::string(slot) + "/" + name + "/Data.ini";
            Configuration weapon;
            if (weapon.load(resources, path) == Result::ok) {
                if (resources.set_configuration_override(path, "PRICE", "ISAVAILABLE", "1") !=
                    Result::ok)
                    return Result::invalid_argument;
                found = true;
                break;
            }
        }
        if (!found) {
            error = "Season unlock weapon configuration unavailable";
            return Result::unavailable;
        }
    }
    return Result::ok;
}

// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:00405c90
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004046ac
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004049db
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:00404c89
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:00404ef5
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004052a4
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0040577e
Result prepare_season_vehicles(ResourceStore& resources, SeasonProfile& profile,
                               std::string_view track, std::uint32_t& seed, std::string& error,
                               SeasonAiPreferences* preferences, SeasonFactoryState* factories) {
    if (profile.player_slot < 0 || profile.player_slot >= 6)
        return Result::invalid_argument;
    Configuration world;
    if (world.load(resources, "Tracks/" + std::string(track) + "/World/Data.txt") != Result::ok)
        return Result::unavailable;
    const auto tires = ResourceStore::canonical(world.value("AI", "TIRES"));
    auto next = profile;
    auto random_state = seed;
    SeasonAiPreferences targets = preferences ? *preferences : SeasonAiPreferences{};
    SeasonFactoryState owners = factories ? *factories : SeasonFactoryState{};
    const auto install_rear = [&](std::string_view character, std::string_view weapon) {
        return construct_rear(owners.characters[ResourceStore::canonical(character)], weapon,
                              random_state);
    };
    if (ensure_season_factories(resources, next, random_state, owners, error) != Result::ok)
        return Result::unavailable;
    std::array<std::unique_ptr<GarageSession>, 6> garages;
    for (std::size_t i = 0; i < 6; ++i) {
        if (i == static_cast<std::size_t>(profile.player_slot))
            continue;
        GarageVehicleState state;
        if (season_garage_state(resources, next.racers[i], state, error) != Result::ok)
            return Result::unavailable;
        garages[i] = std::make_unique<GarageSession>(resources);
        if (garages[i]->restore(std::move(state), track, error) != Result::ok)
            return Result::unavailable;
    }
    const auto same = [](std::string_view a, std::string_view b) {
        return ResourceStore::canonical(a) == ResourceStore::canonical(b);
    };
    const auto buy = [&](GarageSession& garage, GarageSelection selection, bool& changed) {
        GarageQuote quote;
        if (garage.quote(selection, quote, error) != Result::ok)
            return Result::invalid_argument;
        changed = false;
        // Installed rows in the player UI offer a sale; AI purchase routines return false.
        if (quote.action != GarageAction::buy && quote.action != GarageAction::repair)
            return Result::ok;
        if (!quote.affordable)
            return Result::ok;
        return garage.transact(selection, true, changed, error);
    };
    const auto enabled = [](const GarageItem& item) {
        std::vector<std::size_t> result;
        for (std::size_t i = 0; i < item.products.size(); ++i)
            if (item.products[i].available)
                result.push_back(i);
        return result;
    };
    const auto find_item = [&](GarageSession& garage, GarageCategory category, std::string_view name)
        -> std::optional<std::size_t> {
        const auto items = garage.items(category);
        for (std::size_t i = 0; i < items.size(); ++i)
            if (same(items[i].name, name))
                return i;
        return {};
    };
    // Each stage completes for all AI vehicles before the next stage begins.
    for (auto& garage : garages) {
        if (!garage)
            continue;
        const auto items = garage->items(GarageCategory::tires);
        const auto item = find_item(*garage, GarageCategory::tires, tires);
        if (!item)
            return Result::unavailable;
        for (std::size_t quality = items[*item].products.size(); quality-- > 0;) {
            if (!items[*item].products[quality].available)
                continue;
            if (same(garage->state().loadout.tires.type, tires) &&
                same(garage->state().loadout.tires.quality, items[*item].products[quality].name))
                break;
            bool changed{};
            if (buy(*garage, {GarageCategory::tires, *item, quality}, changed) != Result::ok)
                return Result::unavailable;
            if (changed)
                break;
        }
    }
    for (auto& garage : garages) {
        if (!garage)
            continue;
        for (const auto part : {"FRONT DAMAGE", "REAR DAMAGE", "RIGHT DAMAGE", "LEFT DAMAGE"}) {
            const auto item = find_item(*garage, GarageCategory::repair, part);
            if (!item)
                return Result::unavailable;
            const auto& products = garage->items(GarageCategory::repair)[*item].products;
            for (const auto level : {"COMPLETE", "MAJOR", "MEDIUM", "MINOR"}) {
                bool changed{};
                for (std::size_t p = 0; p < products.size(); ++p)
                    if (same(products[p].name, level) &&
                        buy(*garage, {GarageCategory::repair, *item, p}, changed) != Result::ok)
                        return Result::unavailable;
                if (changed)
                    break;
            }
        }
    }
    // Nitrous preference draw, then its purchase pass.
    for (auto& garage : garages) {
        if (!garage)
            continue;
        auto& target = targets.characters[ResourceStore::canonical(garage->state().character)];
        const auto item = find_item(*garage, GarageCategory::drivetrain, "NITROUS BOOST");
        if (!item)
            return Result::unavailable;
        const auto& products = garage->items(GarageCategory::drivetrain)[*item];
        const auto choices = enabled(products);
        if (choices.empty())
            return Result::unavailable;
        if (target.nitrous.empty())
            target.nitrous = products.products[choices[original_random(random_state) % choices.size()]].name;
    }
    for (auto& garage : garages) {
        if (!garage)
            continue;
        const auto item = *find_item(*garage, GarageCategory::drivetrain, "NITROUS BOOST");
        const auto& products = garage->items(GarageCategory::drivetrain)[item].products;
        const auto& target = targets.characters[ResourceStore::canonical(garage->state().character)];
        for (std::size_t p = 0; p < products.size(); ++p)
            if (same(products[p].name, target.nitrous)) {
                bool changed{};
                if (buy(*garage, {GarageCategory::drivetrain, item, p}, changed) != Result::ok)
                    return Result::unavailable;
                break;
            }
        if (garage->state().condition.nitrous_ammo == 0) {
            const auto choices = enabled(garage->items(GarageCategory::drivetrain)[item]);
            bool changed{};
            if (buy(*garage, {GarageCategory::drivetrain, item, choices.front()}, changed) != Result::ok)
                return Result::unavailable;
        }
    }
    // Weapon preferences are independent of whether the selected weapon can be afforded.
    for (auto& garage : garages) {
        if (!garage)
            continue;
        auto& target = targets.characters[ResourceStore::canonical(garage->state().character)];
        const auto items = garage->items(GarageCategory::weapons);
        for (std::size_t slot = 0; slot < 3; ++slot) {
            const auto choices = enabled(items[slot]);
            if (choices.empty())
                return Result::unavailable;
            if (target.weapons[slot].empty())
                target.weapons[slot] = items[slot].products[choices[original_random(random_state) % choices.size()]].name;
        }
    }
    for (auto& garage : garages) {
        if (!garage)
            continue;
        const auto& target = targets.characters[ResourceStore::canonical(garage->state().character)];
        const auto items = garage->items(GarageCategory::weapons);
        for (std::size_t slot = 0; slot < 3; ++slot) {
            const auto& installed = garage->state().loadout.weapons[slot];
            if (!installed.empty() && !same(installed, "NONE"))
                continue;
            for (std::size_t p = 0; p < items[slot].products.size(); ++p)
                if (same(items[slot].products[p].name, target.weapons[slot])) {
                    bool changed{};
                    if (buy(*garage, {GarageCategory::weapons, slot, p}, changed) != Result::ok)
                        return Result::unavailable;
                    if (changed && slot == 2 &&
                        install_rear(garage->state().character, items[slot].products[p].name) !=
                            Result::ok)
                        return Result::unavailable;
                    break;
                }
        }
    }
    for (const auto category : {GarageCategory::armor, GarageCategory::drivetrain}) {
        for (auto& garage : garages) {
            if (!garage)
                continue;
            auto& target = targets.characters[ResourceStore::canonical(garage->state().character)];
            const auto items = garage->items(category);
            if (category == GarageCategory::armor && target.armor.type.empty()) {
                if (items.empty())
                    return Result::unavailable;
                const auto item = original_random(random_state) % items.size();
                const auto choices = enabled(items[item]);
                if (choices.empty())
                    return Result::unavailable;
                target.armor = {items[item].name, items[item].products[choices[original_random(random_state) % choices.size()]].name};
            } else if (category == GarageCategory::drivetrain) {
                for (const auto& item : items) {
                    auto& quality = target.drivetrain[ResourceStore::canonical(item.name)];
                    const auto choices = enabled(item);
                    if (choices.empty())
                        return Result::unavailable;
                    if (quality.empty())
                        quality = item.products[choices[original_random(random_state) % choices.size()]].name;
                }
            }
        }
        for (auto& garage : garages) {
            if (!garage)
                continue;
            const auto& target = targets.characters[ResourceStore::canonical(garage->state().character)];
            const auto items = garage->items(category);
            for (std::size_t item = 0; item < items.size(); ++item) {
                if (category == GarageCategory::drivetrain && same(items[item].name, "NITROUS BOOST"))
                    continue;
                if (category == GarageCategory::armor && !same(items[item].name, target.armor.type))
                    continue;
                const auto quality = category == GarageCategory::armor ? target.armor.quality :
                    target.drivetrain.at(ResourceStore::canonical(items[item].name));
                for (std::size_t p = 0; p < items[item].products.size(); ++p)
                    if (same(items[item].products[p].name, quality)) {
                        bool changed{};
                        if (buy(*garage, {category, item, p}, changed) != Result::ok)
                            return Result::unavailable;
                        break;
                    }
            }
        }
    }
    for (std::size_t i = 0; i < 6; ++i)
        if (garages[i] && update_season_racer(garages[i]->state(), next.racers[i], error) != Result::ok)
            return Result::unavailable;
    profile = std::move(next);
    seed = random_state;
    if (preferences)
        *preferences = std::move(targets);
    if (factories)
        *factories = std::move(owners);
    return Result::ok;
}
} // namespace roadwars
