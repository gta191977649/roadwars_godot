#pragma once
#include "game_src/interfaces/host.hpp"
#include "game_src/interfaces/graphics_settings.hpp"
#include "game_src/interfaces/race_debug.hpp"
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/rid.hpp>
#include <godot_cpp/variant/packed_vector4_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include "platform/godot/rendering/entity_state_bridge.hpp"
#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include "platform/godot/rendering/canvas_draw_list.hpp"
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/omni_light3d.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/gpu_particles3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include "game_src/interfaces/classic_graphics.hpp"
#include <map>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace roadwars {
class ServerRenderer final : public Renderer {
  public:
    explicit ServerRenderer(godot::Node& host, bool original_coordinates = false);
    ~ServerRenderer() override;
    Result apply_graphics_quality(const GraphicsSettings& settings);
    void select_race_pipeline(std::string_view track);
    ClassicGraphics& classic_controls() { return classic_; }
    void sync_classic_controls();
    int car_detail() const override { return graphics_settings_.car_detail; }
    ChromeMappingOptions chrome_mapping_options() const override { return chrome_options_; }
    Result set_chrome_mapping_enabled(bool enabled) override {
        chrome_options_.enabled = enabled;
        return Result::ok;
    }
    ServerRenderer(const ServerRenderer&) = delete;
    ServerRenderer& operator=(const ServerRenderer&) = delete;
    MeshHandle upload_mesh(std::span<const Vec3>, std::span<const std::uint32_t>) override;
    void begin_model(std::string_view name) override { bridge_.begin_model(name); }
    void end_model() override { bridge_.end_model(); }
    InstanceHandle create_instance(MeshHandle) override;
    Result update_instance(InstanceHandle, const Transform&) override;
    void destroy_instance(InstanceHandle) override;
    void set_instance_visible(InstanceHandle, bool) override;
    void set_instance_camera_hidden(InstanceHandle, bool) override;
    void set_instance_static(InstanceHandle, bool) override;
    void reset_instance_interpolation(InstanceHandle) override;
    Result set_instance_mesh(InstanceHandle, MeshHandle) override;
    Result update_texture(TextureHandle, std::uint32_t, std::uint32_t,
                          std::span<const std::byte>) override;
    void destroy_mesh(MeshHandle) override;
    void update_camera(const Transform&, float vertical_fov_degrees) override;
    std::size_t live_rids() const;
    Result draw_hud(std::span<const HudQuad>) override;
    void resize_hud(float width, float height);
    void set_first_person(bool enabled) { first_person_ = enabled; }
    void set_hud_visible(bool visible);
    TextureHandle upload_texture(std::uint32_t width, std::uint32_t height,
                                 std::span<const std::byte> rgba) override;
    MaterialHandle create_material(TextureHandle texture, std::array<float, 4> color,
                                   bool transparent) override;
    MaterialHandle create_material(TextureHandle, const MaterialSettings&) override;
    void configure_scene(const SceneSettings&) override;
    void create_fog_fixture(float aspect);
    void create_billboard_fixture();
    godot::Dictionary create_chrome_fixture(float aspect);
    void clear_sky();
    Result configure_sky(std::span<const Vec3>, std::span<const std::array<float, 2>>,
                         std::span<const std::uint32_t>, MaterialHandle) override;
    MeshHandle upload_surface(std::span<const Vec3> positions,
                              std::span<const std::array<float, 2>> uv,
                              std::span<const std::uint32_t> indices,
                              MaterialHandle material) override;
    MeshHandle upload_surface(std::span<const Vec3>, std::span<const std::array<float, 2>>,
                              std::span<const std::uint32_t>, MaterialHandle, std::span<const Vec3>,
                              std::span<const std::array<float, 4>>) override;
    MeshHandle reserve_dynamic_mesh() override;
    Result prewarm_instance_color(InstanceHandle) override;
    MeshHandle write_dynamic_surface(MeshHandle, std::span<const Vec3>,
        std::span<const std::array<float, 2>>, std::span<const std::uint32_t>, MaterialHandle,
        std::span<const Vec3>, std::span<const std::array<float, 4>>) override;
    void destroy_material(MaterialHandle material) override;
    void destroy_texture(TextureHandle texture) override;
    void prewarm_particles(std::uint32_t, MaterialHandle, bool, bool) override;
    ParticleSystemHandle create_particles(std::uint32_t, MaterialHandle, bool = false,
                                          bool = false) override;
    Result set_instance_vertex_color(InstanceHandle, std::uint32_t) override;
    void set_particles_visible(bool visible);
    Result update_particles(ParticleSystemHandle, std::span<const ParticleDrawState>) override;
    void destroy_particles(ParticleSystemHandle) override;

    godot::Dictionary presentation_snapshot();
    const godot::Transform3D& presented_camera_transform() const { return camera_pose_.presented; }
    static bool test_interpolation_history();
    static bool test_graphics_quality();
    void begin_simulation_tick();
    void reset_interpolation();
    void reset_camera_interpolation();
    void set_interpolation_enabled(bool enabled);
    void set_paused(bool paused);
    void present_interpolated(double alpha);
    Vec3 interpolated_camera_position(double alpha);
    RaceDebugCamera race_debug_camera(double alpha);

  private:
    godot::Ref<godot::ImageTexture> world_texture(TextureHandle texture);
    void refresh_world_texture(std::uint64_t texture);
    std::string filtered_surface_code(const std::string& code) const;
    GraphicsSettings graphics_settings_{};
    std::string enhanced_track_;
    ClassicGraphics classic_;
    bool last_classic_active_{};
    int applied_filtering_{-1};
    std::unordered_map<std::uint64_t, MaterialSettings> surface_settings_;
    std::unordered_map<std::string, godot::Ref<godot::Shader>> race_shader_cache_;
    godot::Ref<godot::Shader> compiled_surface_shader(const std::string& source);
    void refresh_surface_shaders();
    std::string surface_shader(const MaterialSettings&, bool enhanced) const;
    bool classic_active() const { return !enhanced_track_.empty() && classic_.enhanced && classic_.view != 1; }
    void load_classic_profile();
    void save_classic_profile();
    void update_classic_environment();
    void update_classic_sky();
    void reset_classic_environment();
    godot::MeshInstance3D* shaft_overlay_{};
    void create_sun_shafts();
    void create_local_lights();
    bool configure_atmosphere_{};
    EnhancedQuality race_quality_;
    void configure_enhanced_lighting(float far_distance, bool initialize);
    void update_local_lights(const godot::Vector3& eye);
    std::vector<godot::OmniLight3D*> local_lights_;
    std::unordered_map<std::uint64_t, godot::Vector3> flare_offsets_;
    std::vector<std::pair<std::uint64_t, godot::Vector3>> light_positions_;
    std::unordered_map<std::uint64_t, godot::Ref<godot::ImageTexture>> world_textures_;
    std::unordered_map<std::uint64_t, godot::Ref<godot::Image>> texture_sources_;
    std::unordered_map<std::uint64_t, std::string> material_shader_sources_;
    using PoseHistory = EntityPose;
    GodotEntityStateBridge bridge_;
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
    godot::RenderingServer* server_{};
    godot::RID viewport_;
    godot::Ref<godot::ShaderMaterial> material_;
    godot::Camera3D* camera_{};
    godot::Ref<godot::Environment> environment_;
    godot::DirectionalLight3D* light_{};
    godot::CanvasLayer* hud_canvas_{};
    CanvasDrawList* hud_control_{};
    godot::Ref<godot::Sky> sky_;
    godot::Ref<godot::ShaderMaterial> sky_material_;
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
        godot::GPUParticles3D* node{};
        godot::Ref<godot::ArrayMesh> geometry;
        godot::RID particles;
        godot::Ref<godot::ShaderMaterial> process_material, draw_material;
        std::uint32_t capacity{};
        bool reserved{};
        bool has_active_particles{true}; // Force the initial empty uniform upload.
        std::array<ParticleUploadBuffers, 2> uploads;
        unsigned next_upload{};
    };
    std::unordered_map<std::uint64_t, ParticleResources> particle_systems_;
    std::unordered_map<std::uint32_t, godot::Ref<godot::Shader>> particle_process_shaders_;
    std::map<std::pair<std::uint32_t, bool>, godot::Ref<godot::Shader>> particle_draw_shaders_;
    ParticleSystemHandle allocate_particles(std::uint32_t, MaterialHandle, bool, bool);
    bool particles_visible_{true}, particles_paused_{};
    std::map<std::tuple<std::uint32_t, std::uint64_t, bool, bool>, std::vector<ParticleSystemHandle>>
        particle_warmups_;
};
} // namespace roadwars
