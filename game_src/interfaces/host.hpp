#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace roadwars {
struct Vec3 {
    float x{}, y{}, z{};
};
struct Transform {
    std::array<Vec3, 3> basis{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    Vec3 origin{};
};
struct MeshHandle {
    std::uint64_t value{};
};
struct TextureHandle {
    std::uint64_t value{};
};
struct HudQuad {
    TextureHandle texture;
    std::array<std::array<float, 2>, 4> positions{}, uv{};
    std::array<std::array<float, 4>, 4> colors{};
    // Isotropic 640x480 reference space, centered horizontally and bottom aligned.
    bool preserve_aspect{};
};
struct MaterialHandle {
    std::uint64_t value{};
};
enum class AlphaMode { opaque, cutout, blend, additive };
struct MaterialSettings {
    std::array<float, 4> color{1, 1, 1, 1};
    AlphaMode alpha_mode{AlphaMode::opaque};
    bool unshaded{}, depth_write{true}, depth_test{true}, fog{true}, opaque_alpha_only{};
    bool billboard_y{};
    TextureHandle chrome_map;
    std::string texture_name;
    bool vehicle_paint{}, garage_material{};
};
// Explicit host adaptation, separate from the original configuration/resource names.
struct ChromeMappingOptions {
    std::optional<bool> enabled;
    std::string texture_path{"Textures/cr1.bmp"};
};
struct SceneSettings {
    Vec3 fog_color{}, directional_light{};
    float ambient_light{}, near_distance{1}, far_distance{400};
    float camera_height{};
};
struct InstanceHandle {
    std::uint64_t value{};
};
struct ParticleSystemHandle {
    std::uint64_t value{};
};
struct EffectLight {
    Vec3 position;
    float energy;
    float range;
    Vec3 colour{1.f, .57f, .22f};
};
// Enhanced optical medium. Automatic retains the pool's smoke or spark family.
enum class ParticleMedium { automatic, tire_smoke, soot, flame, nitrous, energy, dust, impact_ring };
struct ParticleDrawState {
    Vec3 position{};
    float size{};
    std::uint32_t color_argb{}, atlas_frame{};
    bool active{};
    // Optional original per-slot geometry, in the camera-yaw plane.
    std::array<Vec3, 3> triangle{};
    bool custom_triangle{};
    ParticleMedium medium{ParticleMedium::automatic};
    Vec3 direction{};
};
struct InputState {
    float steering{}, throttle{}, brake{};
    bool quit_requested{}, reset_requested{}, handbrake{};
    std::array<bool, 3> weapon_down{}, weapon_requested{};
    bool nitrous_down{}, nitrous_requested{};
    bool current_weapon_down{}, current_weapon_requested{}, cycle_weapon_down{},
        cycle_weapon_requested{};
    bool any_key_down{};
    bool look_back{};
};
enum class Result { ok, invalid_argument, unavailable, not_found };
class ResourceReader {
  public:
    virtual ~ResourceReader() = default;
    virtual Result read(std::string_view path, std::vector<std::byte>& output) = 0;
};
class Logger {
  public:
    virtual ~Logger() = default;
    virtual void log(std::string_view message) = 0;
};
class Renderer {
  public:
    virtual ~Renderer() = default;
    virtual int car_detail() const { return 2; }
    virtual ChromeMappingOptions chrome_mapping_options() const { return {}; }
    virtual Result set_chrome_mapping_enabled(bool) { return Result::unavailable; }
    // Logical 640x480 screen coordinates. Empty submission clears the frontend.
    virtual Result draw_hud(std::span<const HudQuad>) { return Result::unavailable; }
    virtual MeshHandle upload_mesh(std::span<const Vec3> vertices,
                                   std::span<const std::uint32_t> indices) = 0;
    virtual void begin_model(std::string_view) {}
    virtual void end_model() {}
    virtual InstanceHandle create_instance(MeshHandle mesh) = 0;
    virtual Result update_instance(InstanceHandle instance, const Transform& transform) = 0;
    virtual void destroy_instance(InstanceHandle instance) = 0;
    virtual void set_instance_visible(InstanceHandle, bool) {}
    // A view-only mask; it must not overwrite simulation-owned visibility.
    virtual void set_instance_camera_hidden(InstanceHandle, bool) {}
    virtual void set_instance_static(InstanceHandle, bool) {}
    // Visual-only discontinuity: do not interpolate an instance across a teleport.
    virtual void reset_instance_interpolation(InstanceHandle) {}
    virtual Result prewarm_instance_color(InstanceHandle) { return Result::ok; }
    virtual Result set_instance_vertex_color(InstanceHandle, std::uint32_t) {
        return Result::unavailable;
    }
    virtual Result set_instance_mesh(InstanceHandle, MeshHandle) { return Result::unavailable; }
    virtual Result update_texture(TextureHandle, std::uint32_t, std::uint32_t,
                                  std::span<const std::byte>) {
        return Result::unavailable;
    }
    virtual void destroy_mesh(MeshHandle mesh) = 0;
    virtual void update_camera(const Transform& transform, float vertical_fov_degrees) = 0;
    virtual TextureHandle upload_texture(std::uint32_t, std::uint32_t, std::span<const std::byte>) {
        return {};
    }
    virtual MaterialHandle create_material(TextureHandle, std::array<float, 4>, bool) { return {}; }
    virtual MaterialHandle create_material(TextureHandle, const MaterialSettings&) { return {}; }
    virtual bool uses_particle_volumes() const { return false; }
    virtual bool wants_effect_lights() const { return false; }
    virtual void set_effect_lights(std::span<const EffectLight>) {}
    virtual void prepare_garage_lighting(std::span<const InstanceHandle>, Vec3, int, std::string_view) {}
    virtual void show_garage_lighting(InstanceHandle, bool) {}
    virtual void configure_scene(const SceneSettings&) {}
    virtual Result configure_sky(std::span<const Vec3>, std::span<const std::array<float, 2>>,
                                 std::span<const std::uint32_t>, MaterialHandle) {
        return Result::unavailable;
    }
    virtual MeshHandle upload_surface(std::span<const Vec3>, std::span<const std::array<float, 2>>,
                                      std::span<const std::uint32_t>, MaterialHandle) {
        return {};
    }
    virtual MeshHandle upload_surface(std::span<const Vec3>, std::span<const std::array<float, 2>>,
                                      std::span<const std::uint32_t>, MaterialHandle,
                                      std::span<const Vec3>,
                                      std::span<const std::array<float, 4>>) {
        return {};
    }
    // The caller owns this single-surface mesh exclusively. Backends may reuse its storage.
    virtual MeshHandle reserve_dynamic_mesh() { return {}; }
    virtual MeshHandle write_dynamic_surface(MeshHandle, std::span<const Vec3> positions,
        std::span<const std::array<float, 2>> uv, std::span<const std::uint32_t> indices,
        MaterialHandle material, std::span<const Vec3> normals,
        std::span<const std::array<float, 4>> colors) {
        return upload_surface(positions, uv, indices, material, normals, colors);
    }
    virtual void destroy_material(MaterialHandle) {}
    virtual void destroy_texture(TextureHandle) {}
    // Alpha-mixed pools use the lower atlas; flame uses it with additive blending.
    // Optional host-side preparation; does not advance or trigger an effect.
    virtual void prewarm_particles(std::uint32_t, MaterialHandle, bool, bool) {}
    virtual ParticleSystemHandle create_particles(std::uint32_t, MaterialHandle, bool = false,
                                                  bool = false) {
        return {};
    }
    virtual Result update_particles(ParticleSystemHandle, std::span<const ParticleDrawState>) {
        return Result::unavailable;
    }
    virtual void destroy_particles(ParticleSystemHandle) {}
};
// Model traversal can fail while decoding a child. Always restore the parent scope.
class ModelScope {
  public:
    ModelScope(Renderer& renderer, std::string_view name) : renderer_(renderer) {
        renderer_.begin_model(name);
    }
    ~ModelScope() { renderer_.end_model(); }
    ModelScope(const ModelScope&) = delete;
    ModelScope& operator=(const ModelScope&) = delete;
  private:
    Renderer& renderer_;
};
} // namespace roadwars
