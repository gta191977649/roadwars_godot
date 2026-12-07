#include "platform/godot/presentation/scene_state.hpp"
#include "platform/godot/presentation/race_presentation.hpp"
#include <map>
#include <filesystem>
#include <fstream>
#include <stdexcept>
using namespace roadwars;
namespace {
void require(bool value) {
    if (!value)
        throw std::runtime_error("Combat presentation lifecycle contract failed");
}
class Reader final : public ResourceReader {
  public:
    std::filesystem::path root;
    Result read(std::string_view name, std::vector<std::byte>& output) override {
        if (root.empty())
            return Result::not_found;
        std::ifstream file(root / std::filesystem::path(name), std::ios::binary | std::ios::ate);
        if (!file)
            return Result::not_found;
        const auto length = file.tellg();
        if (length < 0)
            return Result::invalid_argument;
        output.resize(static_cast<std::size_t>(length));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(output.data()), length);
        return file ? Result::ok : Result::invalid_argument;
    }
};
using Render = SceneState;
} // namespace
int main(int argc, char** argv) {
    Reader reader;
    ResourceStore resources(reader);
    Render renderer;
    {
        RacePresentation presentation(renderer);
        MeshObject mesh;
        mesh.position = {2, 0, 0};
        MeshObject child;
        child.position = {0, 3, 0};
        MeshPart triangle;
        triangle.positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
        triangle.indices = {0, 1, 2};
        child.parts.push_back(triangle);
        mesh.children.push_back(child);
        std::size_t id{};
        std::string error;
        require(presentation.add_combat_visual(resources, mesh, "Fixture", id, error) ==
                Result::ok);
        require(renderer.entities.size() == 1 && !renderer.entities.begin()->second.visible);
        Transform pose;
        pose.origin = {10, 20, 30};
        pose.basis = {{{0, 0, -1}, {0, 1, 0}, {1, 0, 0}}};
        require(presentation.update_combat_visual(id, pose, true) == Result::ok);
        const auto& instance = renderer.entities.begin()->second;
        require(instance.visible && instance.pose.origin.x == 10 && instance.pose.origin.y == 23 &&
                instance.pose.origin.z == 28);
        require(presentation.update_combat_visual(id, pose, false) == Result::ok);
        require(!instance.visible);
        require(presentation.update_combat_visual(id + 1, pose, true) == Result::invalid_argument);
        presentation.stop();
        presentation.stop();
    }
    require(renderer.entities.empty() && renderer.meshes.empty() && renderer.materials.empty() &&
            renderer.textures.empty());
    if (argc == 2) {
        reader.root = argv[1];
        ResourceStore installed(reader);
        require(installed.open() == Result::ok);
        RacePresentation presentation(renderer);
        require(presentation.configure_particles(installed, 32) == Result::ok);
        require(presentation.configure_tire_particles(installed, 64) == Result::ok);
        std::array<ParticleRenderState, 32> sparks{};
        std::array<ParticleRenderState, 64> tires{};
        sparks[0].active = true;
        sparks[0].position = {1, 2, 3};
        tires[0].active = true;
        tires[0].position = {4, 5, 6};
        require(presentation.update_particles(sparks) == Result::ok);
        require(presentation.update_tire_particles(tires) == Result::ok);
        PresentationCounters counters{};
        auto* previous = active_presentation_counters;
        active_presentation_counters = &counters;
        for (int frame = 0; frame < 10; ++frame) {
            require(presentation.update_particles(sparks) == Result::ok);
            require(presentation.update_tire_particles(tires) == Result::ok);
        }
        active_presentation_counters = previous;
        require(counters[static_cast<std::size_t>(PresentationMetric::scratch_allocations)] == 0);
        require(renderer.particle_pools.size() == 2);
        const auto& smaller = renderer.particle_pools.begin()->second.slots;
        const auto& larger = renderer.particle_pools.rbegin()->second.slots;
        require(smaller[0].position.x == 1 && larger[0].position.x == 4);
        require(!smaller[1].active && !larger[1].active);
        presentation.stop();
        require(renderer.particle_pools.empty());
    }

}
