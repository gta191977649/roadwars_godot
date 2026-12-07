#pragma once
#include "game_src/interfaces/frontend_presentation.hpp"
#include "game_src/unresolved/mesh_scene.hpp"
#include "game_src/unresolved/race_loadout.hpp"
#include "game_src/unresolved/resource_store.hpp"
#include "game_src/unresolved/vehicle_damage_visuals.hpp"
#include "platform/godot/presentation/scene_state.hpp"
#include <functional>
#include <map>

namespace roadwars {
// Bounded fallback used when an original MSH cache is absent.
Result decode_frontend_d3d(std::span<const std::byte>, MeshObject&, std::string& error);

// Godot-host presentation owner. Business/race state is intentionally outside this class.
class GodotFrontendScene final : public FrontendScene {
  public:
    GodotFrontendScene(ResourceStore& resources, SceneState& renderer)
        : resources_(resources), state_(renderer) {}
    ~GodotFrontendScene();
    GodotFrontendScene(const GodotFrontendScene&) = delete;
    GodotFrontendScene& operator=(const GodotFrontendScene&) = delete;
    Result load(std::string_view id, std::string_view character, int variant, std::string& error);
    Result advance(double elapsed_seconds);
    // Empty labels select the first configured item/quality. No purchase or save is performed.
    Result select_store_product(std::string_view item, std::string_view quality,
                                std::string& error);
    using StoreProductResolver =
        std::function<Result(std::string& item, std::string& quality, std::string& error)>;
    Result transition_store_product(std::string_view item, std::string_view quality,
                                    std::string& error, StoreProductResolver resolver = {});
    bool store_transition_active() const { return door_closing_; }
    unsigned drain_store_door_events();
    void cancel_store_transition();
    std::array<float, 2> store_door_positions() const { return door_y_; }
    Result set_vehicle_loadout(const RaceLoadout&, std::string& error,
                               const VehicleDamageVisualState* visual_state = nullptr);
    void stop();
    void set_visible(bool visible);
    bool loaded() const { return loaded_; }
    Vec3 camera_position() const { return eye_; }
    // Independent, static vehicle preview used by host editing tools. No garage transaction.
    Result load_vehicle_preview(std::string_view, const RaceLoadout&,
                                const VehicleDamageVisualState*, std::string& error);
    void pose_vehicle_preview(const Transform&, Vec3 eye, bool visible);
    std::vector<InstanceHandle> preview_entities() const;
    std::array<Vec3, 2> preview_bounds() const;
    std::size_t camera_index() const { return camera_index_; }
    double elapsed_seconds() const { return elapsed_; }

  private:
    struct Draw {
        InstanceHandle instance;
        Transform local;
        int vehicle{-1}, turntable{-1}, sky{-1};
        bool product{};
        bool visible{true};
        int door{-1};
        int body_lod{-1};
        int tire_lod{-1};
    };
    struct CameraPose {
        Vec3 eye, target;
        float seconds{};
    };
    Result read_mesh(const std::string& path, MeshObject&, std::string& error);
    MaterialHandle material(const MeshPart&, const std::string& base, std::uint32_t flags,
                            bool chrome = false);
    void upload(const MeshObject&, const std::string& base, Vec3 parent, int vehicle = -1,
                int turntable = -1, int sky = -1, int door = -1);
    void upload_vehicle(std::string_view name, Vec3 anchor, int index,
                        const RaceLoadout* loadout = nullptr,
                        const VehicleDamageVisualState* visual_state = nullptr);
    void replace_product(const MeshObject&, Vec3 angles, Vec3 speeds,
                         const std::string& texture_base);
    void upload_prizes(std::size_t rank, int money, int points);
    void update_draws();
    void set_camera();
    void step(float dt);
    ResourceStore& resources_;
    SceneState& state_;
    SceneSettings scene_settings_;
    InstanceHandle lighting_owner_;
    bool loaded_{}, victory_{}, store_{}, victory_finished_{};
    bool vehicle_preview_{};
    bool chrome_enabled_{};
    TextureHandle chrome_texture_;
    TextureHandle damage_texture_;
    TextureHandle undamaged_paint_texture_;
    std::string damage_texture_path_;
    TextureTransparency damage_transparency_{};
    double elapsed_{}, debt_{};
    Vec3 eye_{}, velocity_{}, target_{}, stand_{};
    Vec3 product_anchor_{}, product_angles_{}, product_speeds_{};
    std::string character_;
    int store_variant_{};
    std::array<float, 2> door_y_{}, door_open_y_{};
    float door_limit_{}, door_speed_{};
    bool door_closing_{}, bottom_closing_{}, staging_product_{};
    unsigned store_door_events_{};
    MeshObject pending_product_;
    StoreProductResolver pending_product_resolver_;
    std::string pending_texture_base_;
    Vec3 pending_angles_{}, pending_speeds_{};
    std::size_t vehicle_draw_begin_{}, vehicle_mesh_begin_{};
    std::size_t product_draw_begin_{}, product_mesh_begin_{};
    std::size_t camera_index_{};
    float camera_seconds_{}, rotation_speed_{};
    float camera_heading_{}, camera_pitch_{}, heading_speed_{};
    std::vector<CameraPose> cameras_;
    std::vector<Vec3> anchors_;
    std::vector<float> vehicle_angles_, vehicle_heights_, sky_angles_;
    std::vector<std::array<bool, 5>> body_lod_available_;
    std::vector<std::array<bool, 5>> tire_lod_available_;
    std::vector<std::size_t> selected_body_lods_;
    std::vector<Draw> draws_;
    std::vector<MeshHandle> meshes_;
    std::vector<TextureHandle> textures_;
    std::map<std::string, MaterialHandle> materials_;
};
} // namespace roadwars
