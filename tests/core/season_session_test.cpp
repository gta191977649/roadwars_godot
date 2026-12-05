#include "game_src/unresolved/season_rules.hpp"
#include "game_src/unresolved/race_session.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace roadwars;
namespace {
void require(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}
class Files final : public ResourceReader {
  public:
    explicit Files(std::filesystem::path root) : root_(std::move(root)) {}
    Result read(std::string_view name, std::vector<std::byte>& output) override {
        std::ifstream file(root_ / std::filesystem::path(name), std::ios::binary | std::ios::ate);
        if (!file)
            return Result::not_found;
        const auto size = file.tellg();
        if (size < 0)
            return Result::invalid_argument;
        output.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(output.data()), size);
        return file ? Result::ok : Result::invalid_argument;
    }
  private:
    std::filesystem::path root_;
};
bool find_start(const MeshObject& node, Vec3 parent, std::string_view name, TrackSpawn& result) {
    const Vec3 position{parent.x + node.position.x, parent.y + node.position.y,
                         parent.z + node.position.z};
    if (node.name == name) {
        result = {position, node.dummy_heading_degrees};
        return true;
    }
    for (const auto& child : node.children)
        if (find_start(child, position, name, result))
            return true;
    return false;
}
void verify(const RaceSession& session, const SeasonProfile& profile,
            const std::array<GarageVehicleState, 6>& grid, const MeshObject& world,
            const TrackCollision& collision, bool reverse) {
    require(session.racers().size() == 6, "Native six-racer season grid");
    for (std::size_t i = 0; i < 6; ++i) {
        const auto slot = session.season_grid_slot(i);
        const auto& racer = session.racers()[i];
        const auto& state = racer.vehicle->state();
        require(racer.character == profile.racers[slot].character,
                "Profile identity retains standings grid order");
        TrackSpawn spawn;
        require(find_start(world, {}, "Start" + std::to_string(slot + 1) +
                                          (reverse ? "_Reverse" : ""), spawn),
                "Native start dummy exists");
        const auto ground = collision.sample(spawn.position);
        require(ground.hit && state.position.x == spawn.position.x &&
                    state.position.z == spawn.position.z && state.position.y == ground.point.y - .5f &&
                    state.heading_degrees == spawn.heading_degrees,
                "Original slot selects corresponding projected forward/reverse start");
        require(racer.vehicle->equipment().internal_hp == grid[slot].condition.internal_hp &&
                    racer.vehicle->equipment().armor_hp == grid[slot].condition.armor_hp,
                "Profile health retained across race setup/restart");
        const auto* visuals = racer.vehicle->damage_visuals();
        require(visuals && visuals->pixel_pairs().size() == grid[slot].visuals->pixel_pairs.size() &&
                    visuals->marks().size() == grid[slot].visuals->marks.size() &&
                    visuals->deformations().size() == grid[slot].visuals->deformations.size() &&
                    visuals->paint().rgba == grid[slot].visuals->paint.rgba,
                "Saved paint, projectile marks, collision rectangles and dents retained");
        for (std::size_t weapon = 0; weapon < 3; ++weapon)
            require(racer.vehicle->combat()->slot(static_cast<WeaponSlot>(weapon)).ammunition ==
                        grid[slot].weapon_ammunition[weapon],
                    "Native replenished weapon magazine retained");
    }
    require(session.racers()[session.player_index()].character ==
                profile.racers[profile.player_slot].character,
            "Local player remapping preserves original selected slot");
}
} // namespace
int main(int argc, char** argv) {
    try {
        if (argc != 2) {
            std::cout << "Season session original-asset contract skipped (supply game root)\n";
            return 77;
        }
        Files files(argv[1]);
        ResourceStore resources(files);
        require(resources.open() == Result::ok, "Original archive unavailable");
        SeasonLeagueDefinition league;
        std::string error;
        require(load_season_league(resources, "Amateur", league, error) == Result::ok, error);
        std::uint32_t seed = 1;
        SeasonProfile initial;
        auto factories = std::make_shared<SeasonFactoryState>();
        require(initialize_season(resources, initial, "ANIMAL", "Amateur", seed, error,
                                   factories.get()) == Result::ok,
                error);
        SeasonAiPreferences preferences;
        require(prepare_season_vehicles(resources, initial, league.races.front().track, seed,
                                        error, &preferences, factories.get()) == Result::ok, error);
        // Two directions and all six local-player positions exercise the slot permutation.
        for (const bool reverse : {false, true}) {
            const auto found = std::find_if(league.races.begin(), league.races.end(),
                                            [&](const auto& race) { return race.forwards != reverse; });
            require(found != league.races.end(), "Native schedule direction unavailable");
            MeshObject world;
            std::vector<std::byte> bytes;
            require(resources.read("Tracks/" + found->track + "/World/SpatialObject.msh", bytes) ==
                        Result::ok && decode_msh(bytes, world, error) == Result::ok, error);
            TrackCollision collision;
            require(collision.load(resources, found->track, world, error) == Result::ok, error);
            for (std::size_t player_slot = 0; player_slot < 6; ++player_slot) {
                auto profile = initial;
                profile.player_slot = static_cast<std::int32_t>(player_slot);
                std::array<GarageVehicleState, 6> grid;
                for (std::size_t slot = 0; slot < 6; ++slot) {
                    require(season_garage_state(resources, profile.racers[slot], grid[slot], error) ==
                                Result::ok, error);
                    grid[slot].condition.internal_hp *= .75f;
                    auto snapshot = *grid[slot].visuals;
                    snapshot.pixel_pairs.push_back({0, 0, 10, 12, {}});
                    VehicleTextureMark mark;
                    mark.side = 0;
                    mark.rectangles.fill({15, 15, 18, 18});
                    snapshot.marks.push_back(mark);
                    snapshot.deformations.push_back({{0, 0, 0}, {.01f, .002f, .01f}});
                    VehicleDamageVisuals visual;
                    require(visual.load(resources, grid[slot].vehicle,
                                          grid[slot].loadout.paint_job, error) == Result::ok &&
                                visual.repaint_damage_from(snapshot) == Result::ok, error);
                    grid[slot].visuals = visual.capture_state();
                    require(update_season_racer(grid[slot], profile.racers[slot], error) == Result::ok,
                            error);
                }
                require(encode_season_profile(profile, bytes, error) == Result::ok, error);
                SeasonProfile restored;
                require(decode_season_profile(bytes, restored, error) == Result::ok, error);
                for (std::size_t slot = 0; slot < 6; ++slot)
                    require(season_garage_state(resources, restored.racers[slot], grid[slot], error) ==
                                Result::ok, error);
                RaceOptions options;
                options.track = found->track;
                options.car = restored.racers[player_slot].character;
                options.season_grid = grid;
                options.season_player_slot = player_slot;
                options.reverse = reverse;
                options.season_factories = factories;
                options.seed = seed;
                options.laps = 2;
                VehicleParameters parameters;
                require(load_vehicle_metrics(resources, grid[player_slot].vehicle, parameters, error) ==
                            Result::ok, error);
                parameters.tires = grid[player_slot].loadout.tires;
                require(load_vehicle_geometry(resources, grid[player_slot].vehicle, parameters, error) ==
                            Result::ok, error);
                auto player = std::make_unique<VehicleDynamics>();
                require(player->initialize(parameters, collision, error) == Result::ok, error);
                auto session = std::make_unique<RaceSession>();
                require(session->load(resources, collision, options, *player, error) == Result::ok,
                        error);
                auto reset_seed = seed;
                for (int draw = 0; draw < 24; ++draw)
                    original_random(reset_seed);
                require(session->random_state() == reset_seed,
                        "Season retained tire/weapon factories must not consume constructor draws again");
                verify(*session, restored, grid, world, collision, reverse);
                InputState input;
                for (int tick = 0; tick < 10; ++tick)
                    require(session->advance(1.f / 60.f, input, error) == Result::ok, error);
                require(session->restart(error) == Result::ok, error);
                verify(*session, restored, grid, world, collision, reverse);
                const auto selected = session->player_index();
                session->debug_set_insensible(selected, true);
                require(session->debug_insensible(selected) && !session->debug_insensible(0),
                        "Diagnostic invincibility belongs only to the selected participant");
                auto snapshot = session->debug_snapshot(false);
                require(snapshot.equipment[selected].insensible &&
                            snapshot.equipment[selected].maximum_armor_hp ==
                                player->equipment().maximum_armor_hp,
                        "Damage diagram reads live health limits and invincibility");
                const auto position = player->state().position;
                const auto ammo = player->combat()->slot(WeaponSlot::front).ammunition;
                require(session->debug_fix_car(selected) == Result::ok,
                        "Diagnostic full repair succeeds");
                require(player->equipment().internal_hp == player->equipment().maximum_internal_hp &&
                            player->equipment().armor_hp == player->equipment().maximum_armor_hp &&
                            player->equipment().dying_timer == 0,
                        "Fix car restores actual body and all armor regions");
                require(player->damage_visuals()->marks().empty() &&
                            player->damage_visuals()->deformations().empty() &&
                            player->damage_visuals()->pixel_pairs().empty(),
                        "Fix car clears paint damage and dents");
                require(player->state().position.x == position.x &&
                            player->state().position.y == position.y &&
                            player->state().position.z == position.z &&
                            player->combat()->slot(WeaponSlot::front).ammunition == ammo,
                        "Repair retains vehicle position and ammunition");
                session->debug_set_insensible(selected, false);
                require(!session->debug_insensible(selected), "Invincibility can be disabled");
            }
        }
        std::cout << "Season live session: both directions, all player slots, profile reload and restart passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
