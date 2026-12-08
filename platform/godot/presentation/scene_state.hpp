#pragma once
#include "game_src/interfaces/frontend_presentation.hpp"
#include "game_src/interfaces/host.hpp"
#include "game_src/interfaces/presentation_state.hpp"
#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <string>

namespace roadwars {
using MeshHandle = VisualAssetId;
using TextureHandle = PresentationAssetId;
struct UiRect {
    float x{}, y{}, width{}, height{};
    bool operator==(const UiRect&) const = default;
};
struct UiImage {
    TextureHandle texture;
    UiRect rect;
    // Normalized atlas rectangle: left, top, right, bottom. No vertex/index payload.
    std::array<float, 4> atlas{0, 1, 1, 0};
    std::array<float, 4> top{1, 1, 1, 1}, bottom{1, 1, 1, 1};
    float rotation_degrees{}, top_offset_x{};
    std::array<float, 2> pivot{};
    UiLayout layout{UiLayout::center};
    bool operator==(const UiImage& other) const {
        return texture.value == other.texture.value && rect == other.rect && atlas == other.atlas &&
               top == other.top && bottom == other.bottom &&
               rotation_degrees == other.rotation_degrees && top_offset_x == other.top_offset_x &&
               pivot == other.pivot && layout == other.layout;
    }
    void transform_layout(float x, float y, float sx, float sy) {
        rect = {x + rect.x * sx, y + rect.y * sy, rect.width * sx, rect.height * sy};
        top_offset_x *= sx;
    }
};
struct MaterialHandle {
    std::uint64_t value{};
};
enum class AlphaMode { opaque, cutout, blend, additive };
enum class ShowroomMaterial { original, paint_liquid, paint_bottle };
struct MaterialSettings {
    std::array<float, 4> color{1, 1, 1, 1};
    AlphaMode alpha_mode{AlphaMode::opaque};
    bool unshaded{}, depth_write{true}, depth_test{true}, fog{true}, opaque_alpha_only{};
    bool billboard_y{};
    TextureHandle chrome_map;
    TextureHandle undamaged_paint;
    std::string texture_name;
    bool vehicle_paint{}, garage_material{};
    ShowroomMaterial showroom{ShowroomMaterial::original};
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
    bool operator==(const SceneSettings& b) const {
        const auto fields = [](const SceneSettings& a) {
            return std::array{a.fog_color.x,         a.fog_color.y,         a.fog_color.z,
                              a.directional_light.x, a.directional_light.y, a.directional_light.z,
                              a.ambient_light,       a.near_distance,       a.far_distance,
                              a.camera_height};
        };
        return fields(*this) == fields(b);
    }
};
using InstanceHandle = EntityId;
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
enum class ParticleMedium {
    automatic,
    tire_smoke,
    soot,
    flame,
    nitrous,
    energy,
    dust,
    impact_ring,
    engine_fire,
    engine_soot
};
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
    float effect_time{};
};
// Retained host presentation values, without rendering callbacks or command replay.
// Portable gameplay never includes this Godot platform header.
struct SceneState {
    struct Texture {
        std::uint32_t width{}, height{};
        std::vector<std::byte> bytes;
        std::uint64_t revision{1};
    };
    struct Material {
        TextureHandle texture;
        MaterialSettings settings;
    };
    struct Mesh {
        std::vector<Vec3> positions, normals;
        std::vector<std::array<float, 2>> uv;
        std::vector<std::uint32_t> indices;
        std::vector<std::array<float, 4>> colors;
        MaterialHandle material;
        std::uint64_t revision{1};
    };
    struct Group {
        std::string name;
        std::uint64_t parent{};
    };
    struct Entity {
        MeshHandle mesh;
        std::uint64_t parent{};
        Transform pose;
        bool visible{true}, camera_hidden{}, is_static{}, tint_reserved{};
        std::optional<std::uint32_t> tint;
        std::uint64_t revision{1}, snap{}, appearance_revision{1};
    };
    struct ParticlePool {
        std::uint32_t capacity{};
        MaterialHandle material;
        bool tire{}, lower_atlas{};
        std::vector<ParticleDrawState> slots;
        std::uint64_t revision{1};
        bool reserved{};
    };
    struct Room {
        std::vector<InstanceHandle> parts;
        Vec3 focus;
        int variant{};
        std::string character;
        bool visible{};
    };
    struct Sky {
        Mesh mesh;
        std::uint64_t revision{};
    };
    // Invalidated identities, not draw commands. Values remain authoritative and retained.
    // Capacity survives acknowledgements; repeated writes coalesce before native realization.
    struct Changes {
        std::vector<std::uint64_t> ids;
        void mark(std::uint64_t id) { ids.push_back(id); }
        void normalize() {
            std::sort(ids.begin(), ids.end());
            ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        }
        void clear() { ids.clear(); }
    };
    Changes changed_textures, changed_materials, changed_meshes, changed_entities, changed_groups,
        changed_particles, changed_rooms;
    void normalize_changes() {
        for (auto* changes :
             {&changed_textures, &changed_materials, &changed_meshes, &changed_entities,
              &changed_groups, &changed_particles, &changed_rooms})
            changes->normalize();
    }
    void acknowledge_changes() {
        for (auto* changes :
             {&changed_textures, &changed_materials, &changed_meshes, &changed_entities,
              &changed_groups, &changed_particles, &changed_rooms})
            changes->clear();
    }
    std::map<std::uint64_t, Texture> textures;
    std::map<std::uint64_t, Material> materials;
    std::map<std::uint64_t, Mesh> meshes;
    std::map<std::uint64_t, Entity> entities;
    std::map<std::uint64_t, Group> groups;
    std::map<std::uint64_t, ParticlePool> particle_pools;
    std::map<std::uint64_t, Room> rooms;
    std::vector<UiImage> ui;
    std::vector<EffectLight> lights;
    SceneSettings environment;
    Transform camera;
    float camera_fov{50};
    std::uint64_t camera_revision{}, environment_revision{}, ui_revision{}, lights_revision{};
    Sky sky;
    bool results_room{}, volumes{}, effect_lights{};
    int detail{2};
    ChromeMappingOptions chrome{true, "Textures/16cr1.bmp"};
    int car_detail() const { return detail; }
    ChromeMappingOptions chrome_mapping_options() const { return chrome; }
    Result set_chrome_mapping_enabled(bool value) {
        chrome.enabled = value;
        return Result::ok;
    }
    bool uses_particle_volumes() const { return volumes; }
    bool wants_effect_lights() const { return effect_lights; }
    Result ui_images(std::span<const UiImage> values) {
        for (const auto& image : values)
            if (!textures.contains(image.texture.value))
                return Result::invalid_argument;
        if (values.size() == ui.size() && std::equal(values.begin(), values.end(), ui.begin()))
            return Result::ok;
        ui.assign(values.begin(), values.end());
        ++ui_revision;
        return Result::ok;
    }
    TextureHandle define_texture(std::uint32_t width, std::uint32_t height,
                                 std::span<const std::byte> bytes) {
        if (!valid_texture(width, height, bytes.size()))
            return {};
        const auto id = next_++;
        textures.emplace(id, Texture{width, height, {bytes.begin(), bytes.end()}});
        changed_textures.mark(id);
        return {id};
    }
    Result revise_texture(TextureHandle id, std::uint32_t width, std::uint32_t height,
                          std::span<const std::byte> bytes) {
        if (!textures.contains(id.value) || !valid_texture(width, height, bytes.size()))
            return Result::invalid_argument;
        auto& data = textures.at(id.value);
        if (data.width != width || data.height != height)
            ++ui_revision;
        data.width = width;
        data.height = height;
        data.bytes.assign(bytes.begin(), bytes.end());
        ++data.revision;
        changed_textures.mark(id.value);
        return Result::ok;
    }
    MaterialHandle define_material(TextureHandle texture, const MaterialSettings& settings) {
        if (texture.value && !textures.contains(texture.value))
            return {};
        const auto id = next_++;
        materials.emplace(id, Material{texture, settings});
        changed_materials.mark(id);
        return {id};
    }
    MaterialHandle define_material(TextureHandle texture, std::array<float, 4> color,
                                   bool transparent) {
        MaterialSettings settings;
        settings.color = color;
        settings.alpha_mode = transparent ? AlphaMode::blend : AlphaMode::opaque;
        return define_material(texture, settings);
    }
    MeshHandle define_mesh(std::span<const Vec3> positions,
                           std::span<const std::uint32_t> indices) {
        return define_surface(positions, {}, indices, {}, {}, {});
    }
    MeshHandle define_surface(std::span<const Vec3> p, std::span<const std::array<float, 2>> uv,
                              std::span<const std::uint32_t> indices, MaterialHandle material,
                              std::span<const Vec3> normals = {},
                              std::span<const std::array<float, 4>> colors = {}) {
        if (p.empty() || indices.empty() || indices.size() % 3 ||
            (!uv.empty() && uv.size() != p.size()) ||
            (!normals.empty() && normals.size() != p.size()) ||
            (!colors.empty() && colors.size() != p.size()))
            return {};
        for (auto index : indices)
            if (index >= p.size())
                return {};
        if (material.value && !materials.contains(material.value))
            return {};
        const auto id = next_++;
        meshes.emplace(id, Mesh{{p.begin(), p.end()},
                                {normals.begin(), normals.end()},
                                {uv.begin(), uv.end()},
                                {indices.begin(), indices.end()},
                                {colors.begin(), colors.end()},
                                material});
        changed_meshes.mark(id);
        return {id};
    }
    MeshHandle reserve_surface() {
        const auto id = next_++;
        meshes.emplace(id, Mesh{});
        changed_meshes.mark(id);
        return {id};
    }
    MeshHandle revise_surface(MeshHandle id, std::span<const Vec3> p,
                              std::span<const std::array<float, 2>> uv,
                              std::span<const std::uint32_t> indices, MaterialHandle material,
                              std::span<const Vec3> normals,
                              std::span<const std::array<float, 4>> colors) {
        if (!id.value)
            return define_surface(p, uv, indices, material, normals, colors);
        if (!meshes.contains(id.value) || p.empty() || indices.empty() || indices.size() % 3 ||
            (!uv.empty() && uv.size() != p.size()) ||
            (!normals.empty() && normals.size() != p.size()) ||
            (!colors.empty() && colors.size() != p.size()) ||
            (material.value && !materials.contains(material.value)))
            return {};
        for (auto index : indices)
            if (index >= p.size())
                return {};
        auto& mesh = meshes.at(id.value);
        mesh.positions.assign(p.begin(), p.end());
        mesh.uv.assign(uv.begin(), uv.end());
        mesh.indices.assign(indices.begin(), indices.end());
        mesh.normals.assign(normals.begin(), normals.end());
        mesh.colors.assign(colors.begin(), colors.end());
        mesh.material = material;
        ++mesh.revision;
        changed_meshes.mark(id.value);
        return id;
    }

    void open_group(std::string_view name) {
        const auto id = next_++;
        groups.emplace(id, Group{std::string(name), group_});
        changed_groups.mark(id);
        group_ = id;
    }
    void close_group() {
        auto id = group_;
        group_ = groups.at(id).parent;
        prune(id);
    }
    InstanceHandle add_entity(MeshHandle mesh) {
        if (!meshes.contains(mesh.value))
            return {};
        const auto id = next_++;
        entities.emplace(id, Entity{mesh, group_, {}, true, false, false, false, std::nullopt});
        changed_entities.mark(id);
        return {id};
    }
    Result set_pose(InstanceHandle id, const Transform& pose) {
        if (!entities.contains(id.value))
            return Result::not_found;
        auto& e = entities.at(id.value);
        if (same_pose(e.pose, pose))
            return Result::ok;
        e.pose = pose;
        ++e.revision;
        changed_entities.mark(id.value);
        return Result::ok;
    }
    void set_visibility(InstanceHandle id, bool value) {
        auto& e = entities.at(id.value);
        if (e.visible == value)
            return;
        e.visible = value;
        ++e.appearance_revision;
        ++e.revision;
        changed_entities.mark(id.value);
    }
    void set_camera_mask(InstanceHandle id, bool value) {
        auto& e = entities.at(id.value);
        if (e.camera_hidden == value)
            return;
        e.camera_hidden = value;
        ++e.appearance_revision;
        ++e.revision;
        changed_entities.mark(id.value);
    }
    void set_static(InstanceHandle id, bool value) {
        auto& e = entities.at(id.value);
        if (e.is_static == value)
            return;
        e.is_static = value;
        ++e.appearance_revision;
        ++e.revision;
        changed_entities.mark(id.value);
    }
    void snap_entity(InstanceHandle id) {
        ++entities.at(id.value).snap;
        changed_entities.mark(id.value);
    }
    Result retain_entity_tint(InstanceHandle id) {
        if (entities.at(id.value).tint_reserved)
            return Result::ok;
        entities.at(id.value).tint_reserved = true;
        ++entities.at(id.value).appearance_revision;
        changed_entities.mark(id.value);
        ++entities.at(id.value).revision;
        return Result::ok;
    }
    Result set_tint(InstanceHandle id, std::uint32_t color) {
        auto& e = entities.at(id.value);
        if (e.tint == color)
            return Result::ok;
        e.tint = color;
        ++e.appearance_revision;
        ++e.revision;
        changed_entities.mark(id.value);
        return Result::ok;
    }
    Result set_asset(InstanceHandle id, MeshHandle mesh) {
        if (!meshes.contains(mesh.value))
            return Result::not_found;
        auto& e = entities.at(id.value);
        if (e.mesh.value == mesh.value)
            return Result::ok;
        e.mesh = mesh;
        ++e.appearance_revision;
        ++e.revision;
        changed_entities.mark(id.value);
        return Result::ok;
    }
    void erase_entity(InstanceHandle id) {
        const auto found = entities.find(id.value);
        if (found == entities.end())
            return;
        auto group = found->second.parent;
        entities.erase(found);
        changed_entities.mark(id.value);
        rooms.erase(id.value);
        changed_rooms.mark(id.value);
        prune(group);
    }
    void erase_mesh(MeshHandle id) {
        if (meshes.erase(id.value))
            changed_meshes.mark(id.value);
    }
    void erase_material(MaterialHandle id) {
        if (materials.erase(id.value))
            changed_materials.mark(id.value);
    }
    void erase_texture(TextureHandle id) {
        if (textures.erase(id.value))
            changed_textures.mark(id.value);
    }
    void set_camera(const Transform& pose, float fov) {
        camera = pose;
        camera_fov = fov;
        ++camera_revision;
    }
    void scene_settings(const SceneSettings& value) {
        if (environment == value)
            return;
        environment = value;
        ++environment_revision;
    }
    Result sky_settings(std::span<const Vec3> p, std::span<const std::array<float, 2>> uv,
                        std::span<const std::uint32_t> indices, MaterialHandle material) {
        sky.mesh = Mesh{{p.begin(), p.end()},
                        {},
                        {uv.begin(), uv.end()},
                        {indices.begin(), indices.end()},
                        {},
                        material};
        ++sky.revision;
        return Result::ok;
    }
    void effect_light_state(std::span<const EffectLight> value) {
        lights.assign(value.begin(), value.end());
        ++lights_revision;
    }
    void room_state(std::span<const InstanceHandle> parts, Vec3 focus, int variant,
                    std::string_view character) {
        if (parts.empty())
            return;
        rooms[parts.front().value] =
            Room{{parts.begin(), parts.end()}, focus, variant, std::string(character)};
        changed_rooms.mark(parts.front().value);
    }
    void room_visibility(InstanceHandle id, bool visible) {
        if (rooms.contains(id.value) && rooms.at(id.value).visible != visible) {
            rooms.at(id.value).visible = visible;
            changed_rooms.mark(id.value);
        }
    }
    void results_visibility(bool visible) { results_room = visible; }
    ParticleSystemHandle reserve_particle_pool(std::uint32_t capacity, MaterialHandle material,
                                               bool tire, bool lower) {
        const auto handle = allocate_particle_pool(capacity, material, tire, lower);
        if (handle.value)
            particle_pools.at(handle.value).reserved = true;
        return handle;
    }
    ParticleSystemHandle define_particle_pool(std::uint32_t capacity, MaterialHandle material,
                                              bool tire = false, bool lower = false) {
        for (auto& [id, pool] : particle_pools)
            if (pool.reserved && pool.capacity == capacity &&
                pool.material.value == material.value && pool.tire == tire &&
                pool.lower_atlas == lower) {
                pool.reserved = false;
                ++pool.revision;
                changed_particles.mark(id);
                return {id};
            }
        return allocate_particle_pool(capacity, material, tire, lower);
    }
    Result particle_state(ParticleSystemHandle id, std::span<const ParticleDrawState> values) {
        if (!particle_pools.contains(id.value) ||
            particle_pools.at(id.value).capacity != values.size())
            return Result::invalid_argument;
        auto& p = particle_pools.at(id.value);
        p.slots.assign(values.begin(), values.end());
        ++p.revision;
        changed_particles.mark(id.value);
        return Result::ok;
    }
    void erase_particle_pool(ParticleSystemHandle id) {
        if (particle_pools.erase(id.value))
            changed_particles.mark(id.value);
    }

  private:
    ParticleSystemHandle allocate_particle_pool(std::uint32_t capacity, MaterialHandle material,
                                                bool tire, bool lower) {
        if (!capacity || !materials.contains(material.value))
            return {};
        const auto id = next_++;
        particle_pools.emplace(id, ParticlePool{capacity, material, tire, lower,
                                                std::vector<ParticleDrawState>(capacity)});
        changed_particles.mark(id);
        return {id};
    }
    static bool same_pose(const Transform& a, const Transform& b) {
        const auto equal = [](Vec3 x, Vec3 y) { return x.x == y.x && x.y == y.y && x.z == y.z; };
        return equal(a.origin, b.origin) && equal(a.basis[0], b.basis[0]) &&
               equal(a.basis[1], b.basis[1]) && equal(a.basis[2], b.basis[2]);
    }
    static bool valid_texture(std::uint32_t width, std::uint32_t height, std::size_t bytes) {
        return width && height &&
               std::size_t(width) <= std::numeric_limits<std::size_t>::max() / height / 4 &&
               bytes == std::size_t(width) * height * 4;
    }
    void prune(std::uint64_t id) {
        while (id && id != group_ && groups.contains(id)) {
            for (const auto& [key, e] : entities)
                if (e.parent == id)
                    return;
            for (const auto& [key, g] : groups)
                if (g.parent == id)
                    return;
            const auto parent = groups.at(id).parent;
            groups.erase(id);
            changed_groups.mark(id);
            id = parent;
        }
    }
    std::uint64_t next_{1}, group_{};
};
class SceneGroup {
  public:
    SceneGroup(SceneState& scene, std::string_view name) : scene_(scene) {
        scene_.open_group(name);
    }
    ~SceneGroup() { scene_.close_group(); }
    SceneGroup(const SceneGroup&) = delete;
    SceneGroup& operator=(const SceneGroup&) = delete;

  private:
    SceneState& scene_;
};
} // namespace roadwars
