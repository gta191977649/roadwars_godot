#include "platform/godot/presentation/scene_state.hpp"
#include "platform/godot/presentation/race_presentation.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
using namespace roadwars;
class RenderProbeReader final : public ResourceReader {
  public:
    explicit RenderProbeReader(std::filesystem::path root) : root_(std::move(root)) {}
    Result read(std::string_view name, std::vector<std::byte>& bytes) override {
        std::ifstream input(root_ / std::filesystem::path(name), std::ios::binary | std::ios::ate);
        if (!input)
            return Result::not_found;
        const auto size = input.tellg();
        if (size < 0)
            return Result::invalid_argument;
        bytes.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(bytes.data()), size);
        return input ? Result::ok : Result::invalid_argument;
    }

  private:
    std::filesystem::path root_;
};

using AnimationRenderer = SceneState;
int main(int argc, char** argv) {
    if (argc != 2)
        return 2;
    RenderProbeReader reader(argv[1]);
    ResourceStore resources(reader);
    if (resources.open() != Result::ok)
        return 1;
    AnimationRenderer renderer;
    RacePresentation race(renderer);
    std::string error;
    for (const auto track : {"Dark Forest", "Underground"}) {
        if (race.load(resources, track, "Animal", error) != Result::ok) {
            std::cerr << error;
            return 1;
        }
        const auto initial_updates = renderer.entities;
        race.update_vehicle({1, 2, 3}, 45);
        race.apply_camera(original_camera_frame({3, 4, 5}, {}, 123, 25));
        unsigned sprites = 0;
        for (const auto& [id, entity] : renderer.entities)
            if (renderer.materials.at(renderer.meshes.at(entity.mesh.value).material.value).settings.billboard_y) {
                ++sprites;
                if (!entity.is_static ||
                    renderer.entities[id].revision != initial_updates.at(id).revision)
                    return 1;
            }
        if (std::string_view(track) == "Dark Forest" && sprites < 200)
            return 1;
        std::cout << track << ": GPU billboard surfaces=" << sprites << '\n';
        race.update_track_animation(0);
        const auto before = renderer.entities;
        race.update_track_animation(1);
        unsigned changed = 0;
        for (const auto& [id, entity] : renderer.entities) {
            const auto& p=entity.pose;
            const auto& old = before.at(id).pose;
            if (p.basis[0].x != old.basis[0].x || p.basis[1].y != old.basis[1].y ||
                p.basis[2].z != old.basis[2].z) {
                ++changed;
                if (p.origin.x != old.origin.x || p.origin.y != old.origin.y ||
                    p.origin.z != old.origin.z)
                    return 1;
            }
        }
        std::cout << track << ": animated surfaces=" << changed << '\n';
        if (changed == 0)
            return 1;
        race.stop();
        if (!renderer.entities.empty())
            return 1;
    }
    for (const auto car :
         {"Animal", "Avenging Angel", "Bud The Crud", "Daisy", "Electra", "Heartbreaker", "Kitiara",
          "Niki Roadkill", "Radcliff", "Romulus", "Sarge", "Wainright"}) {
        if (race.load(resources, "Dark Forest", car, error) != Result::ok) {
            std::cerr << car << ": " << error;
            return 1;
        }
        const auto initial=renderer.entities;
        VehicleState state;state.reverse_engaged=true;race.update_lights(state);
        for(const auto& [id,e]:renderer.entities) if(e.visible!=initial.at(id).visible) return 1;
        state.brake_amount=.01f;race.update_lights(state);
        std::vector<std::uint64_t> brake_lights;
        for(const auto& [id,e]:renderer.entities) if(e.visible!=initial.at(id).visible) {if(!e.visible) return 1;brake_lights.push_back(id);}
        if(brake_lights.empty()) return 1;
        const auto updated=renderer.entities;race.update_lights(state);
        for(auto id:brake_lights) if(renderer.entities.at(id).revision!=updated.at(id).revision) return 1;
        state = {};
        race.update_lights(state);
        for(auto id:brake_lights) if(renderer.entities.at(id).visible) return 1;
        std::cout << car << ": brake overlay off/reverse/on/release passed\n";
        race.stop();
        if (!renderer.entities.empty())
            return 1;
    }
}
