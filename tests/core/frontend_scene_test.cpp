#include "platform/godot/presentation/scene_state.hpp"
#include "platform/godot/presentation/frontend_scene.hpp"
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>

using namespace roadwars;
namespace {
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
using SceneRenderer = SceneState;
void u32(std::vector<std::byte>& bytes, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<std::byte>((value >> shift) & 255));
}
} // namespace
int main(int argc, char** argv) {
    std::vector<std::byte> bytes;
    u32(bytes, 1);
    bytes.resize(36); // Root name is empty, type zero and no children.
    u32(bytes, 0);
    u32(bytes, 0);
    u32(bytes, 1);
    MeshObject object;
    std::string error;
    assert(decode_frontend_d3d(bytes, object, error) == Result::ok);
    bytes.push_back(std::byte{});
    assert(decode_frontend_d3d(bytes, object, error) == Result::invalid_argument);
    assert(decode_frontend_d3d({}, object, error) == Result::invalid_argument);
    if (argc > 1) {
        Files files(argv[1]);
        ResourceStore resources(files);
        assert(resources.open() == Result::ok);
        assert(resources.read("Characters/Shared/Garage/SpatialObject.D3D", bytes) == Result::ok);
        assert(decode_frontend_d3d(bytes, object, error) == Result::ok);
        assert(object.name == "Garage" && object.children.size() == 31);
        assert(object.parts.size() == 3);
        bytes.pop_back();
        assert(decode_frontend_d3d(bytes, object, error) == Result::invalid_argument);
        SceneRenderer renderer;
        GodotFrontendScene scene(resources, renderer);
        for (const auto* vehicle :
             {"Animal", "Avenging Angel", "Bud The Crud", "Daisy", "Electra", "Heartbreaker",
              "Kitiara", "Niki Roadkill", "Radcliff", "Romulus", "Sarge", "Wainright"}) {
            if (scene.load("modify_vehicle", vehicle, 0, error) != Result::ok) {
                std::cerr << vehicle << ": " << error << '\n';
                return 1;
            }
            if (std::none_of(renderer.materials.begin(),renderer.materials.end(),[](const auto& item){return item.second.settings.chrome_map.value!=0;})) {
                std::cerr << vehicle << ": no chrome material bound in vehicle preview\n";
                return 1;
            }
            const auto allocated = renderer.meshes.size();
            const auto stable_instances = renderer.entities.size();
            renderer.detail = 2;
            assert(scene.advance(1.0 / 60) == Result::ok);
            const auto visibility=[&](){std::vector<bool> result;for(const auto& [id,e]:renderer.entities)result.push_back(e.visible);return result;};
            const auto high_visibility = visibility();
            renderer.detail = 0;
            assert(scene.advance(1.0 / 60) == Result::ok);
            assert(visibility() != high_visibility);
            for (int change = 0; change < 12; ++change) {
                renderer.detail = change % 3;
                assert(scene.advance(1.0 / 60) == Result::ok);
                assert(renderer.meshes.size() == allocated && renderer.entities.size() == stable_instances);
            }
            renderer.detail = 2;
            RaceLoadout loadout;
            loadout.paint_job = 2;
            loadout.tires = {"Street", "Best"};
            loadout.weapons[0] = "Machine Gun";
            loadout.weapons[1] = "Gatling Gun";
            loadout.weapons[2] = "Missile Jammer";
            if (scene.set_vehicle_loadout(loadout, error) != Result::ok) {
                std::cerr << vehicle << ": selected loadout: " << error << '\n';
                return 1;
            }
            assert(scene.advance(.1) == Result::ok);
            for (const auto& [id, mesh] : renderer.meshes) {
                const auto& settings = renderer.materials.at(mesh.material.value).settings;
                assert(!ResourceStore::canonical(settings.texture_name).ends_with("/XXFIELD.BMP"));
            }
            const auto armed_meshes = renderer.meshes.size();
            const auto armed_instances = renderer.entities.size();
            // A side weapon remains equipped but stowed throughout Garage display.
            // Removing it must not remove any visible geometry or mount housing.
            loadout.weapons[1].clear();
            assert(scene.set_vehicle_loadout(loadout, error) == Result::ok);
            assert(scene.advance(.1) == Result::ok);
            assert(renderer.meshes.size() == armed_meshes);
            assert(renderer.entities.size() == armed_instances);
            scene.stop();
            if (!(renderer.entities.empty() && renderer.meshes.empty() && renderer.materials.empty() && renderer.textures.empty())) {
                std::cerr << vehicle << ": frontend resources retained after stop\n";
                return 1;
            }
        }
        assert(scene.load("modify_vehicle", "ANIMAL", 0, error) == Result::ok);
        VehicleDamageVisuals damage;
        assert(damage.load(resources, "ANIMAL", 2, error) == Result::ok);
        const auto positions=[&](){std::vector<float> result;for(const auto& [id,mesh]:renderer.meshes) for(const auto p:mesh.positions) {result.push_back(p.x);result.push_back(p.y);result.push_back(p.z);}return result;};
        const auto fresh_state = damage.capture_state();
        RaceLoadout damage_loadout;
        damage_loadout.paint_job = 2;

        assert(scene.set_vehicle_loadout(damage_loadout, error, &fresh_state) == Result::ok);
        const auto fresh_positions = positions();
        auto damaged_state = fresh_state;
        damaged_state.paint.rgba[0] = std::byte{123};
        const auto impact = damage.body_lod(0).parts.front().positions.front();
        damaged_state.deformations.push_back({impact, {.05f, .04f, .03f}});

        assert(scene.set_vehicle_loadout(damage_loadout, error, &damaged_state) == Result::ok);
        assert(positions() != fresh_positions);
        bool uploaded_paint{};
        for (const auto& [handle, pixels] : renderer.textures) {
            (void)handle;
            uploaded_paint |= pixels.bytes == damaged_state.paint.rgba;
        }
        assert(uploaded_paint);

        assert(scene.set_vehicle_loadout(damage_loadout, error, &fresh_state) == Result::ok);
        assert(positions() == fresh_positions);
        scene.stop();
        assert((renderer.entities.empty() && renderer.meshes.empty() && renderer.materials.empty() && renderer.textures.empty()));
        unsigned unavailable_products{};
        for (int variant = 0; variant <= 6; ++variant) {
            if (scene.load("modify_vehicle", "ANIMAL", variant, error) != Result::ok) {
                std::cerr << error << '\n';
                return 1;
            }
            assert(!renderer.entities.empty());
            const auto first_product_count = renderer.entities.size();
            if (variant != 0) {
                assert(scene.select_store_product({}, {}, error) == Result::ok);
                assert(renderer.entities.size() == first_product_count);
                assert(scene.select_store_product("../invalid", {}, error) ==
                       Result::invalid_argument);
                const auto open = scene.store_door_positions();
                const auto identities=[&](){std::set<std::uint64_t> ids;for(const auto& [id,e]:renderer.entities)ids.insert(id);return ids;};
                const auto original_instances = identities();
                assert(scene.transition_store_product({}, {}, error) == Result::ok);
                assert(scene.store_transition_active());
                assert(scene.transition_store_product("../invalid", {}, error) ==
                       Result::invalid_argument);
                assert(scene.store_transition_active());
                assert(scene.drain_store_door_events() == 0);
                assert(identities() == original_instances);
                assert(scene.advance(1.0 / 60) == Result::ok);
                const auto moving = scene.store_door_positions();
                assert(moving[0] < open[0] && moving[1] > open[1]);
                for (int tick = 0; scene.store_transition_active() && tick < 600; ++tick)
                    assert(scene.advance(1.0 / 60) == Result::ok);
                assert(!scene.store_transition_active());
                assert(scene.drain_store_door_events() == 1);
                assert(scene.drain_store_door_events() == 0);
                assert(identities() != original_instances);
                assert(scene.advance(4) == Result::ok);
                assert(scene.store_door_positions() == open);
                assert(scene.transition_store_product({}, {}, error) == Result::ok);
                assert(scene.advance(1.0 / 60) == Result::ok);
                scene.cancel_store_transition();
                assert(scene.select_store_product({}, {}, error) == Result::ok);
                assert(scene.advance(2) == Result::ok);
                assert(!scene.store_transition_active() && scene.drain_store_door_events() == 0);
                assert(scene.store_door_positions() == open);
                assert(scene.transition_store_product({}, {}, error) == Result::ok);
                scene.stop();
                assert(scene.drain_store_door_events() == 0);
                assert(!scene.store_transition_active());
                assert((renderer.entities.empty() && renderer.meshes.empty() && renderer.materials.empty() && renderer.textures.empty()));
                assert(scene.load("modify_vehicle", "ANIMAL", variant, error) == Result::ok);
                constexpr std::array<std::string_view, 6> categories{
                    "Tires", "Drive Train", "Weapons", "Armor", "Repair", "Paint Job"};
                const auto base =
                    "Cars/Shared/" + std::string(categories[static_cast<std::size_t>(variant - 1)]);
                Configuration category;
                assert(category.load(resources, base + "/Data.ini") == Result::ok);
                for (int item = 0;; ++item) {
                    const auto name = category.value("ORDERING", "ITEM" + std::to_string(item));
                    if (name.empty())
                        break;
                    Configuration type;
                    assert(type.load(resources, base + "/" + name + "/Data.ini") == Result::ok);
                    for (int quality = 0;; ++quality) {
                        const auto label = type.value("ORDERING", "ITEM" + std::to_string(quality));
                        if (label.empty() && quality != 0)
                            break;
                        Configuration product = type;
                        if (!label.empty())
                            assert(product.load(resources, base + "/" + name + "/" + label +
                                                               "/Data.ini") == Result::ok);
                        float available{1};
                        product.number("PRICE", "ISAVAILABLE", available);
                        if (available == 0)
                            ++unavailable_products;
                        if (scene.select_store_product(name, label, error) != Result::ok) {
                            std::cerr << base << '/' << name << '/' << label << ": " << error
                                      << '\n';
                            return 1;
                        }
                        if (variant == 6 && available != 0) {
                            bool liquid{}, bottle{};
                            for (const auto& [id, entity] : renderer.entities) {
                                if (!entity.visible) continue;
                                const auto& mesh = renderer.meshes.at(entity.mesh.value);
                                const auto& settings = renderer.materials.at(mesh.material.value).settings;
                                liquid |= settings.showroom == ShowroomMaterial::paint_liquid;
                                if (settings.showroom == ShowroomMaterial::paint_bottle) {
                                    bottle = true;
                                    assert(!settings.depth_write && settings.alpha_mode == AlphaMode::blend);
                                }
                            }
                            assert(liquid && bottle);
                        }
                        if (item == 0 && quality == 0) {
                            const auto config_path = base + "/" + name +
                                                     (label.empty() ? "" : "/" + label) +
                                                     "/Data.ini";
                            assert(resources.set_configuration_override(
                                       config_path, "PRICE", "ISAVAILABLE", "0") == Result::ok);
                            assert(scene.select_store_product(name, label, error) == Result::ok);
                            ++unavailable_products;
                            assert(scene.transition_store_product(name, label, error) ==
                                   Result::ok);
                            assert(scene.advance(4) == Result::ok);
                            assert(!scene.store_transition_active());
                            assert(scene.drain_store_door_events() == 1);
                            resources.clear_configuration_overrides(config_path);
                        }
                        if (label.empty())
                            break;
                    }
                }
            }
            assert(scene.advance(1) == Result::ok);
            assert(scene.advance(-1) == Result::invalid_argument);
            scene.stop();
            assert((renderer.entities.empty() && renderer.meshes.empty() && renderer.materials.empty() && renderer.textures.empty()));
        }
        assert(unavailable_products > 0);
        assert(scene.load("modify_vehicle", "ANIMAL", 3, error) == Result::ok);
        unsigned obsolete_resolutions{}, current_resolutions{};
        std::string installed_at_threshold = "Gatling Gun", resolved_product;
        assert(scene.transition_store_product("Side", "Gatling Gun", error,
                                              [&](std::string&, std::string&, std::string&) {
                                                  ++obsolete_resolutions;
                                                  return Result::unavailable;
                                              }) == Result::ok);
        assert(scene.advance(1.0 / 60) == Result::ok);
        const auto closing_positions = scene.store_door_positions();
        assert(scene.select_store_product("Front", "20mm Cannon", error) == Result::ok);
        assert(scene.store_transition_active() &&
               scene.store_door_positions() == closing_positions &&
               scene.drain_store_door_events() == 0);
        assert(scene.transition_store_product(
                   "Side", "Gatling Gun", error,
                   [&](std::string& item, std::string& quality, std::string&) {
                       ++current_resolutions;
                       item = "Side";
                       quality = installed_at_threshold;
                       resolved_product = quality;
                       return Result::ok;
                   }) == Result::ok);
        installed_at_threshold = "Guided Missile";
        assert(current_resolutions == 0 && obsolete_resolutions == 0);
        assert(scene.advance(4) == Result::ok);
        assert(current_resolutions == 1 && obsolete_resolutions == 0 &&
               resolved_product == "Guided Missile" && scene.drain_store_door_events() == 1);
        assert(scene.transition_store_product("Side", "Gatling Gun", error,
                                              [&](std::string&, std::string&, std::string&) {
                                                  ++obsolete_resolutions;
                                                  return Result::unavailable;
                                              }) == Result::ok);
        scene.cancel_store_transition();
        assert(scene.advance(4) == Result::ok && obsolete_resolutions == 0);
        scene.stop();
        assert((renderer.entities.empty() && renderer.meshes.empty() && renderer.materials.empty() && renderer.textures.empty()));
        std::array<float, 2> doors_at_30{};
        for (const int fps : {30, 144}) {
            assert(scene.load("modify_vehicle", "ANIMAL", 3, error) == Result::ok);
            assert(scene.transition_store_product({}, {}, error) == Result::ok);
            for (int frame = 0; frame < fps / 2; ++frame)
                assert(scene.advance(1.0 / fps) == Result::ok);
            if (fps == 30)
                doors_at_30 = scene.store_door_positions();
            else
                assert(doors_at_30 == scene.store_door_positions());
            scene.stop();
            assert((renderer.entities.empty() && renderer.meshes.empty() && renderer.materials.empty() && renderer.textures.empty()));
        }
        if (scene.load("victory_defeat", "ANIMAL", 0, error) != Result::ok) {
            std::cerr << error << '\n';
            return 1;
        }
        // Mode 9 initially looks toward Cam1, rather than away from the whole room.
        assert(renderer.entities.size() > 60); // Room, three cars, portraits and prize glyphs.
        assert(scene.camera_index() == 0);
        assert(scene.advance(2) == Result::ok);
        assert(scene.camera_index() == 0);
        assert(scene.advance(1.0 / 60) == Result::ok);
        assert(scene.camera_index() == 1);
        scene.stop();
        assert((renderer.entities.empty() && renderer.meshes.empty() && renderer.materials.empty() && renderer.textures.empty()));
        assert(scene.load("modify_vehicle", "ANIMAL", 0, error) == Result::ok);
        // The first garage arrival eye and Stand share height; +Z is camera backward.
        assert(std::abs(renderer.camera.basis[2].y) < .001f);
        assert(renderer.camera.basis[2].x < -.5f && renderer.camera.basis[2].z > .5f);
        for (int frame = 0; frame < 600; ++frame)
            assert(scene.advance(1.0 / 30) == Result::ok);
        assert(scene.camera_index() == 1);
        const auto first = scene.camera_position();
        scene.stop();
        assert(scene.load("modify_vehicle", "ANIMAL", 0, error) == Result::ok);
        for (int frame = 0; frame < 2880; ++frame)
            assert(scene.advance(1.0 / 144) == Result::ok);
        const auto second = scene.camera_position();
        assert(first.x == second.x && first.y == second.y && first.z == second.z);
        scene.stop();
        assert((renderer.entities.empty() && renderer.meshes.empty() && renderer.materials.empty() && renderer.textures.empty()));

        std::cout << "Original frontend scene assets, frame-rate and teardown checks passed\n";
    }
    std::cout << "Frontend D3D boundaries passed\n";
}
