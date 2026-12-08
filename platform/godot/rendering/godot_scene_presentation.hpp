#pragma once
#include "game_src/core/entity_state_bridge.hpp"
#include "game_src/interfaces/classic_graphics.hpp"
#include "game_src/interfaces/graphics_settings.hpp"
#include "game_src/interfaces/race_debug.hpp"
#include "platform/godot/presentation/scene_state.hpp"
#include "platform/godot/rendering/entity_scene.hpp"
#include "platform/godot/rendering/ui_controls.hpp"
#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/gpu_particles3d.hpp>
#include <godot_cpp/classes/fog_volume.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/occluder_instance3d.hpp>
#include <godot_cpp/classes/omni_light3d.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/spot_light3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_vector4_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <map>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace roadwars {
class RaceRoute;
class TrackCollision;
class GodotScenePresentation final {
  public:
    SceneState& scene_state() {
        state_.detail = graphics_settings_.car_detail;
        state_.chrome = chrome_options_;
        state_.volumes = uses_particle_volumes();
        state_.effect_lights = wants_effect_lights();
        return state_;
    }
    void consume_scene();
    explicit GodotScenePresentation(godot::Node& host, bool original_coordinates = false);
    ~GodotScenePresentation();
    Result apply_graphics_quality(const GraphicsSettings& settings);
    void select_race_pipeline(std::string_view track);
    void set_ground_course(const RaceRoute&, const TrackCollision&);
    ClassicGraphics& classic_controls() { return classic_; }
    void sync_classic_controls();
    int car_detail() const { return graphics_settings_.car_detail; }
    ChromeMappingOptions chrome_mapping_options() const { return chrome_options_; }
    Result set_chrome_mapping_enabled(bool enabled) {
        chrome_options_.enabled = enabled;
        state_.chrome.enabled = enabled;
        return Result::ok;
    }
    GodotScenePresentation(const GodotScenePresentation&) = delete;
    GodotScenePresentation& operator=(const GodotScenePresentation&) = delete;
    std::size_t live_rids() const;
    void resize_hud(float width, float height);
    void set_first_person(bool enabled) { first_person_ = enabled; }
    void set_hud_visible(bool visible);
    bool uses_particle_volumes() const {
        return classic_active() && classic_.vfx && classic_.view == 0;
    }
    bool wants_effect_lights() const;
    void create_fog_fixture(float aspect);
    void create_billboard_fixture();
    godot::Dictionary create_chrome_fixture(float aspect);
    void clear_sky();
    void set_particles_visible(bool visible);
    godot::Dictionary presentation_snapshot();
    void sync_preview_camera_lights();
    const godot::Transform3D& presented_camera_transform() const { return camera_pose_.presented; }
    float presented_camera_fov() const { return camera_->get_fov(); }
    static bool test_interpolation_history();
    static bool test_graphics_quality();
    void begin_simulation_tick();
    void reset_interpolation();
    void reset_camera_interpolation();
    void set_interpolation_enabled(bool enabled);
    void set_paused(bool paused);
    void present_interpolated(double alpha);
    void present_water(double seconds);
    Vec3 interpolated_camera_position(double alpha);
    RaceDebugCamera race_debug_camera(double alpha);

  private:
    MeshHandle upload_mesh(std::span<const Vec3>, std::span<const std::uint32_t>, MeshHandle existing = {});
    InstanceHandle create_instance(MeshHandle, godot::Node3D* parent = nullptr);
    Result update_instance(InstanceHandle, const Transform&);
    void destroy_instance(InstanceHandle);
    void set_instance_visible(InstanceHandle, bool);
    void set_instance_camera_hidden(InstanceHandle, bool);
    void set_instance_static(InstanceHandle, bool);
    void reset_instance_interpolation(InstanceHandle);
    Result set_instance_mesh(InstanceHandle, MeshHandle);
    Result update_texture(TextureHandle, std::uint32_t, std::uint32_t, std::span<const std::byte>);
    void destroy_mesh(MeshHandle);
    void update_camera(const Transform&, float vertical_fov_degrees);
    Result apply_ui_state(std::span<const UiImage>);
    TextureHandle upload_texture(std::uint32_t width, std::uint32_t height,
                                 std::span<const std::byte> rgba);
    MaterialHandle create_material(TextureHandle texture, std::array<float, 4> color,
                                   bool transparent);
    MaterialHandle create_material(TextureHandle, const MaterialSettings&);
    void set_effect_lights(std::span<const EffectLight>);
    void prepare_garage_lighting(std::span<const InstanceHandle>, Vec3, int, std::string_view);
    void show_results_room(bool visible);
    void show_garage_lighting(InstanceHandle, bool);
    void configure_scene(const SceneSettings&);
    Result configure_sky(std::span<const Vec3>, std::span<const std::array<float, 2>>,
                         std::span<const std::uint32_t>, MaterialHandle);
    MeshHandle upload_surface(std::span<const Vec3> positions,
                              std::span<const std::array<float, 2>> uv,
                              std::span<const std::uint32_t> indices, MaterialHandle material);
    MeshHandle upload_surface(std::span<const Vec3>, std::span<const std::array<float, 2>>,
                              std::span<const std::uint32_t>, MaterialHandle, std::span<const Vec3>,
                              std::span<const std::array<float, 4>>);
    MeshHandle reserve_dynamic_mesh();
    Result prewarm_instance_color(InstanceHandle);
    MeshHandle write_dynamic_surface(MeshHandle, std::span<const Vec3>,
                                     std::span<const std::array<float, 2>>,
                                     std::span<const std::uint32_t>, MaterialHandle,
                                     std::span<const Vec3>, std::span<const std::array<float, 4>>);
    void destroy_material(MaterialHandle material);
    void destroy_texture(TextureHandle texture);
    ParticleSystemHandle create_particles(std::uint32_t, MaterialHandle, bool = false,
                                          bool = false);
    Result set_instance_vertex_color(InstanceHandle, std::uint32_t);
    Result update_particles(ParticleSystemHandle, std::span<const ParticleDrawState>);
    void destroy_particles(ParticleSystemHandle);

    SceneState state_;
    struct StateBinding {
        std::uint64_t native{}, revision{}, snap{}, appearance{};
    };
    std::map<std::uint64_t, StateBinding> state_textures_, state_materials_, state_meshes_,
        state_entities_, state_particles_;
    std::map<std::uint64_t, godot::Node3D*> state_groups_;
    std::map<std::uint64_t, bool> state_rooms_;
    std::uint64_t state_camera_{}, state_environment_{}, state_ui_{}, state_sky_{}, state_lights_{};
    bool consuming_{}, ui_resize_pending_{}, force_scene_config_{true};
    std::vector<UiImage> state_ui_images_;
    std::vector<InstanceHandle> state_snap_entities_;
    std::uint64_t scene_sync_visits_{};
    godot::Ref<godot::ImageTexture> world_texture(TextureHandle texture);
    void refresh_world_texture(std::uint64_t texture, bool update_existing = false);
    std::string filtered_surface_code(const std::string& code) const;
    GraphicsSettings graphics_settings_{};
    std::string enhanced_track_;
    godot::Node3D* material_lab_{};
    ClassicGraphics classic_;
    bool last_classic_active_{};
    int applied_filtering_{-1};
    std::unordered_map<std::uint64_t, MaterialSettings> surface_settings_;
    std::unordered_map<std::string, godot::Ref<godot::Shader>> race_shader_cache_;
    godot::Ref<godot::Shader> compiled_surface_shader(const std::string& source);
    void bind_vehicle_finish(const godot::Ref<godot::ShaderMaterial>&, const MaterialSettings&);
    void configure_vehicle_paint_lighting(const godot::Ref<godot::ShaderMaterial>&, bool garage) const;
    void bind_showroom_finish(const godot::Ref<godot::ShaderMaterial>&, const MaterialSettings&);
    std::array<godot::Ref<godot::Texture2D>, 5> showroom_normals_, showroom_orm_;
    void configure_vehicle_reflection(const godot::Ref<godot::ShaderMaterial>&,
                                      const MaterialSettings&, bool enhanced);
    godot::Ref<godot::Shader> vehicle_glass_shader_;
    void refresh_surface_shaders();
    void update_particle_materials();
    godot::PackedVector4Array particle_fire_;
    bool vfx_active() const;
    godot::Ref<godot::ArrayMesh> particle_volume_box_;
    godot::Ref<godot::ImageTexture> ridge_texture_, weather_noise_;
    godot::Ref<godot::ImageTexture> cover_texture_;
    godot::Ref<godot::Texture2D> ground_layers_, vehicle_finishes_;
    godot::Ref<godot::Texture2D> vehicle_structure_normal_, vehicle_structure_orm_, vehicle_panel_normal_;
    godot::Ref<godot::Image> tire_contact_image_;
    godot::Ref<godot::ImageTexture> tire_contact_texture_;
    std::unordered_set<uint64_t> ground_wheels_;
    std::unordered_map<uint64_t, std::vector<godot::Vector3>> brake_emitters_;
    void cache_brake_emitters(uint64_t id, const godot::Ref<godot::ArrayMesh>& mesh);
    void update_brake_reflections(const godot::Vector3& eye);
    void update_ground_contacts(const godot::Vector3& eye);
    godot::Vector4 ground_grime_patch_;
    enum class GroundKind { none, pavement, grit, sand, snow, ice, stone, metal, verge, curb };
    std::unordered_map<std::string, GroundKind> ground_materials_;
    godot::Vector4 ground_path_shape_;
    godot::Vector3 ground_wear_tint_, ground_edge_tint_;
    struct GroundGate {
        godot::Vector3 line;
        godot::Vector2 left, right;
    };
    struct GroundSegment {
        GroundGate a, b;
    };
    std::vector<GroundSegment> ground_segments_;
    godot::Ref<godot::ImageTexture> ground_cells_, ground_lines_;
    godot::Vector4 ground_bounds_;
    void bake_ground_course();
    godot::Vector4 cover_bounds_;
    struct SkyVertex {
        godot::Vector3 position;
        godot::Vector2 uv;
    };
    std::vector<SkyVertex> sky_triangles_;
    godot::PackedByteArray ridge_samples_;
    float sun_aperture() const;
    bool cover_prepared_{};
    void prepare_track_cover();
    void set_track_shadow_casting(InstanceHandle, bool enhanced);
    void bind_track_cover(const godot::Ref<godot::ShaderMaterial>&) const;
    struct InteriorBake {
        struct Lamp {
            godot::Vector3 point, colour, direction;
            float range{}, energy{};
            bool ambient_probe{};
        };
        std::vector<Lamp> lamps;
        godot::Ref<godot::ImageTexture> grid, probes;
        godot::Vector4 bounds;
        godot::Vector3 focus;
        std::string label;
        int variant{-1};
        int fixture_start{};
    };
    std::map<uint64_t, InteriorBake> interiors_;
    InteriorBake* active_interior_{};
    godot::Node3D* interior_rig_{};
    std::vector<godot::SpotLight3D*> interior_lamps_;
    godot::Ref<godot::Image> lamp_state_;
    godot::Ref<godot::ImageTexture> lamp_state_texture_;
    std::vector<int> active_lamps_;
    std::unordered_map<uint64_t, uint64_t> material_diffuse_;
    std::unordered_map<uint64_t, uint64_t> interior_mesh_keys_, interior_texture_keys_;
    static uint64_t interior_hash(uint64_t, const void*, size_t);
    bool restore_interior(InteriorBake&, const godot::String&);
    void bake_interior(InteriorBake&, std::span<const InstanceHandle>);
    void activate_interior(InteriorBake*);
    void bind_interior(const godot::Ref<godot::ShaderMaterial>&) const;
    void position_interior_lamps(const godot::Vector3&);
    std::string surface_shader(const MaterialSettings&, bool enhanced) const;
    bool classic_active() const {
        return !enhanced_track_.empty() && classic_.enhanced && classic_.view != 1;
    }
    void load_classic_profile();
    void save_classic_profile();
    void update_classic_environment();
    bool results_room_visible_{};
    void update_scene_bloom();

    void update_classic_sky();
    void configure_clouds(const godot::Ref<godot::ShaderMaterial>&) const;
    void configure_cloud_shadow(const godot::Ref<godot::ShaderMaterial>&) const;
    void reset_classic_environment();
    godot::MeshInstance3D* shaft_overlay_{};
    void create_sun_shafts();
    godot::MeshInstance3D* tunnel_shafts_{};
    godot::Ref<godot::ShaderMaterial> tunnel_shaft_material_;
    godot::Node3D* water_mirror_{};
    godot::Node3D* station_skylight_{};
    godot::Node3D* weather_lights_{};
    bool configure_atmosphere_{};
    EnhancedQuality race_quality_;
    std::unordered_set<uint64_t> water_materials_;
    void configure_enhanced_lighting(float far_distance, bool initialize);
    std::unordered_map<std::uint64_t, godot::Ref<godot::ImageTexture>> world_textures_;
    std::unordered_map<std::uint64_t, godot::Ref<godot::Image>> texture_sources_;
    std::unordered_map<std::uint64_t, std::string> material_shader_sources_;
    using PoseHistory = EntityPose;
    GodotEntityScene bridge_;
    EntityStateBridge entity_states_;
    std::unordered_map<std::uint64_t, godot::OccluderInstance3D*> occluders_;
    void update_native_occluder(InstanceHandle);
    void publish_entity_frame();
    void apply_pose(InstanceHandle id, const Transform& transform);
    void apply_camera(const Transform& transform, float fov);
    std::unordered_map<std::uint64_t, PoseHistory> instance_poses_;
    PoseHistory camera_pose_;
    float camera_fov_{50}, previous_camera_fov_{50}, presented_camera_fov_{50};
    bool interpolation_enabled_{};
    bool first_person_{};
    float hud_width_{640}, hud_height_{480};
    std::vector<std::array<godot::Vector2, 4>> aspect_hud_pixels_;
    godot::Viewport* viewport_{};
    godot::Ref<godot::ShaderMaterial> material_;
    godot::Camera3D* camera_{};
    godot::Ref<godot::Environment> environment_;
    godot::DirectionalLight3D* light_{};
    godot::CanvasLayer* hud_canvas_{};
    std::unique_ptr<UiControls> hud_control_;
    godot::Ref<godot::Sky> sky_;
    godot::Ref<godot::ShaderMaterial> sky_material_;
    godot::Ref<godot::Shader> still_sky_shader_, cloud_sky_shader_;
    bool original_coordinates_{};
    // User-authorized installed-resource compatibility, not an original filename fallback.
    ChromeMappingOptions chrome_options_{true, "Textures/16cr1.bmp"};
    SceneSettings scene_settings_{};
    std::uint64_t next_handle_{1};
    std::unordered_map<std::uint64_t, godot::Ref<godot::ArrayMesh>> meshes_;
    std::unordered_map<std::uint64_t, godot::MeshInstance3D*> instances_;
    std::unordered_map<std::uint64_t, std::uint64_t> mesh_materials_;
    struct ColorMaterial {
        godot::Ref<godot::ShaderMaterial> material;
        std::uint64_t source{};
    };
    std::unordered_map<std::uint64_t, ColorMaterial> instance_color_materials_;
    std::unordered_map<std::uint64_t, godot::Ref<godot::ImageTexture>> textures_;
    std::unordered_map<std::uint64_t, godot::Ref<godot::ShaderMaterial>> materials_;
    std::unordered_map<std::uint64_t, godot::Ref<godot::ImageTexture>> material_textures_;
    std::unordered_set<std::uint64_t> billboard_materials_, static_instances_;
    std::unordered_set<std::uint64_t> chrome_materials_;
    struct ParticleUploadBuffers {
        godot::PackedVector4Array positions, colors, data, triangles_ab, triangles_c;
    };
    struct ParticleResources {
        struct SmokeVolume {
            godot::FogVolume* node{};
            godot::Ref<godot::ShaderMaterial> material;
            bool visible{};
        };
        godot::GPUParticles3D* node{};
        godot::Ref<godot::ArrayMesh> geometry;
        godot::Ref<godot::ShaderMaterial> process_material, draw_material;
        std::uint32_t capacity{};
        godot::Ref<godot::Shader> original_draw, enhanced_draw;
        godot::Ref<godot::ImageTexture> atlas;
        bool lower_atlas{}, reserved{}, smoke_capable{};
        bool has_active_particles{true}; // Force the initial empty uniform upload.
        std::array<ParticleUploadBuffers, 2> uploads;
        unsigned next_upload{};
        std::vector<SmokeVolume> smoke;
        bool smoke_visible{};
    };
    void configure_particle_material(ParticleResources&);
    bool uses_froxel_smoke() const;
    bool has_visible_smoke() const;
    void sync_smoke_environment();
    void prepare_smoke_volumes(ParticleResources&);
    void update_smoke_volumes(ParticleResources&, const godot::Vector4*,
                              const godot::Vector4*, const godot::Vector4*,
                              const godot::Vector4*, const godot::Vector4*);
    godot::Ref<godot::Shader> smoke_volume_shader_;
    std::unordered_map<std::uint64_t, ParticleResources> particle_systems_;
    std::unordered_map<std::uint32_t, godot::Ref<godot::Shader>> particle_process_shaders_;
    std::map<std::tuple<std::uint32_t, bool, bool>, godot::Ref<godot::Shader>>
        particle_draw_shaders_;
    ParticleSystemHandle allocate_particles(std::uint32_t, MaterialHandle, bool, bool);
    bool particles_visible_{true}, particles_paused_{};

};
} // namespace roadwars
