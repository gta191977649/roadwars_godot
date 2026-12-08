#include "platform/godot/rendering/godot_scene_presentation.hpp"
#include "track_environments.hpp"
#include <godot_cpp/classes/config_file.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <algorithm>
#include <cmath>

namespace roadwars {
namespace {
using namespace godot;
constexpr char kOverrides[] = "user://enhanced_environments.cfg";
Color colour(const ClassicGraphics::RGB& c) { return Color(c[0], c[1], c[2]); }

void read_section(const ConfigFile& cfg, const String& track, ClassicGraphics& g) {
    if (!cfg.has_section(track))
        return;
    for (auto table : {std::span<const ClassicParameter>(kClassicParameters),
                       std::span<const ClassicParameter>(kVfxParameters),
                       std::span<const ClassicParameter>(kGroundParameters)})
    for (auto field : table) {
        const Variant value = cfg.get_value(track, field.key, g.*field.member);
        if (value.get_type() == Variant::FLOAT || value.get_type() == Variant::INT) {
            const float n = value;
            if (std::isfinite(n))
                g.*field.member = std::clamp(n, field.low, field.high);
        }
    }
    for (auto field : kClassicColours) {
        if (!cfg.has_section_key(track, field.key))
            continue;
        const String html = cfg.get_value(track, field.key);
        if (Color::html_is_valid(html)) {
            const Color c = Color::html(html);
            g.*field.member = {c.r, c.g, c.b};
        }
    }
    auto boolean = [&](const char* key, bool& target) {
        const Variant value = cfg.get_value(track, key, target);
        if (value.get_type() == Variant::BOOL)
            target = value;
    };
    auto integer = [&](const char* key, int& target, int lo, int hi) {
        const Variant value = cfg.get_value(track, key, target);
        if (value.get_type() == Variant::INT)
            target = std::clamp(int(value), lo, hi);
    };
    for (auto table : {std::span<const ClassicSwitch>(kClassicSwitches),
                       std::span<const ClassicSwitch>(kVfxSwitches)})
    for (auto field : table)
        boolean(field.label, g.*field.member);
    boolean("sun_disc", g.sun_disc);
    integer("filtering", g.filtering, 0, 4);
    integer("ao_quality", g.ao_quality, 0, 4);
    integer("shadow_resolution", g.shadow_resolution, 512, 8192);
}
} // namespace
bool GodotScenePresentation::vfx_active() const {
    return classic_active() && classic_.vfx && classic_.view == 0 &&
           godot::RenderingServer::get_singleton()->get_current_rendering_method() == "forward_plus";
}

bool GodotScenePresentation::uses_froxel_smoke() const {
    return vfx_active() && classic_.lit_particles && classic_.particle_light > .001f &&
           race_quality_.shadows < 2;
}

bool GodotScenePresentation::has_visible_smoke() const {
    return particles_visible_ && std::any_of(particle_systems_.begin(), particle_systems_.end(),
        [](const auto& entry) { return !entry.second.reserved && entry.second.smoke_visible; });
}

void GodotScenePresentation::sync_smoke_environment() {
    if (environment_.is_null()) return;
    const bool mist = classic_.atmosphere && classic_.height_fog &&
                      classic_.mist_depth > 0 && classic_.height_density > 0;
    const bool enabled = vfx_active() && (mist || (uses_froxel_smoke() && has_visible_smoke()));
    if (environment_->is_volumetric_fog_enabled() != enabled)
        environment_->set_volumetric_fog_enabled(enabled);
}

void GodotScenePresentation::configure_particle_material(ParticleResources& pool) {
    const bool volume = uses_particle_volumes() && pool.enhanced_draw.is_valid();
    auto& mat = pool.draw_material;
    const auto& shader = volume ? pool.enhanced_draw : pool.original_draw;
    if (mat->get_shader() != shader) mat->set_shader(shader);
    pool.process_material->set_shader_parameter("volume_draw", volume);
    const auto& mesh = volume ? particle_volume_box_ : pool.geometry;
    if (pool.node->get_draw_pass_mesh(0) != mesh) {
        pool.node->set_draw_pass_mesh(0, mesh);
        pool.node->set_material_override(volume ? mat : godot::Ref<godot::ShaderMaterial>{});
    }
    mat->set_shader_parameter("original_texture", pool.atlas);
    mat->set_shader_parameter("atlas_v", pool.lower_atlas ? godot::Vector2(.609f, 1.f) : godot::Vector2(.218f, .609f));
    const bool froxels = volume && pool.smoke_capable && uses_froxel_smoke();
    if (froxels) prepare_smoke_volumes(pool);
    for (auto& puff : pool.smoke) {
        if (!froxels) {
            puff.node->set_visible(false);
            puff.visible = false;
            pool.smoke_visible = false;
        }
        puff.material->set_shader_parameter("density_noise", weather_noise_);
    }
    const auto& latest = pool.uploads[pool.next_upload ^ 1];
    if (froxels && latest.positions.size() == pool.capacity)
        update_smoke_volumes(pool, latest.positions.ptr(), latest.colors.ptr(), latest.data.ptr(),
            latest.triangles_ab.is_empty() ? nullptr : latest.triangles_ab.ptr(),
            latest.triangles_c.is_empty() ? nullptr : latest.triangles_c.ptr());
    if (!volume) return;
    mat->set_shader_parameter("froxel_smoke", froxels);
    const float wind = classic_.wind_angle * .01745329252f;
    mat->set_shader_parameter("plume_wind", godot::Vector2(std::cos(wind), std::sin(wind)) *
        std::min(classic_.wind_speed, 4.f));
    bind_track_cover(mat);
    mat->set_shader_parameter("density_noise", weather_noise_);
    mat->set_shader_parameter("particle_range", classic_.particle_range);
    mat->set_shader_parameter("contact_fade", classic_.soft_particles ? classic_.soft_range : 0.f);
    mat->set_shader_parameter("scatter_strength", classic_.lit_particles ? classic_.particle_light : 0.f);
    mat->set_shader_parameter("volume_steps", race_quality_.shadows == 2 ? 14 : race_quality_.shadows == 1 ? 9 : 6);
}

void GodotScenePresentation::update_particle_materials() {
    for (auto& [id, pool] : particle_systems_) configure_particle_material(pool);
}

void GodotScenePresentation::load_classic_profile() {
    using namespace godot;
    constexpr int distances[]{35, 90, 160}, resolutions[]{1024, 2048, 4096};
    classic_.shadow_distance = distances[race_quality_.shadows];
    classic_.shadow_resolution = resolutions[race_quality_.shadows];
    classic_.ao_quality = race_quality_.shadows == 2 ? 2 : 0;
    classic_.occlusion = race_quality_.shadows > 0;
    classic_.distance_fog = classic_.height_fog = race_quality_.fog > 0;
    classic_.shafts = race_quality_.shafts > 0;
    classic_.clouds = classic_.soft_particles = race_quality_.fog > 0;
    classic_.cloud_shadows = race_quality_.shadows > 0;
    classic_.particle_range = race_quality_.shadows == 0 ? 85.f :
                              race_quality_.shadows == 2 ? 220.f : 170.f;
    const String track = String::utf8(enhanced_track_.c_str());
    Ref<ConfigFile> cfg;
    cfg.instantiate();
    ground_grime_patch_ = {};
    ground_materials_.clear();
    ground_path_shape_ = {0.82f, 0.50f, 7.0f, 0.30f};
    ground_edge_tint_ = {0.08f, 0.06f, 0.04f};
    ground_wear_tint_ = {-0.16f, -0.16f, -0.16f};
    ridge_samples_.clear();
    ridge_texture_.unref();
    if (cfg->parse(kTrackEnvironments) == OK) {
        read_section(*cfg.ptr(), track, classic_);
        ground_path_shape_ = cfg->get_value(track, "ground_path_shape", ground_path_shape_);
        ground_edge_tint_ = cfg->get_value(track, "ground_edge_tint", ground_edge_tint_);
        ground_wear_tint_ = cfg->get_value(track, "ground_wear_tint", ground_wear_tint_);
        for (auto [key, kind] : {std::pair{"pavement", GroundKind::pavement}, {"grit", GroundKind::grit},
                {"sand", GroundKind::sand}, {"snow", GroundKind::snow}, {"ice", GroundKind::ice},
                {"stone", GroundKind::stone}, {"metal", GroundKind::metal},
                {"verge", GroundKind::verge}, {"curb", GroundKind::curb}}) {
            const String names = cfg->get_value(track, String("ground_") + key, "");
            for (const auto& stem : names.split(",", false))
                ground_materials_[std::string(stem.strip_edges().utf8().get_data()) + ".bmp"] = kind;
        }
        if (cfg->has_section_key(track, "ground_grime_patch"))
            ground_grime_patch_ = cfg->get_value(track, "ground_grime_patch");
        const String horizon = cfg->get_value(track, "ridge_uv", "");
        const auto bytes = horizon.hex_decode();
        if (bytes.size() == 64) ridge_samples_ = bytes;
        if (bytes.size() == 64)
            ridge_texture_ = ImageTexture::create_from_image(Image::create_from_data(64, 1, false, Image::FORMAT_L8, bytes));
    }
    if (ground_layers_.is_null())
        ground_layers_ = ResourceLoader::get_singleton()->load("res://ground_layers.png");
    if (tire_contact_image_.is_null()) {
        tire_contact_image_ = Image::create_empty(16, 3, false, Image::FORMAT_RGBAF);
        tire_contact_image_->fill(Color(0, 0, 0, 0));
        tire_contact_texture_ = ImageTexture::create_from_image(tire_contact_image_);
    }
    if (weather_noise_.is_null()) {
        PackedByteArray bytes;
        bytes.resize(256 * 256);
        uint32_t seed = 7193;
        auto* pixels = bytes.ptrw();
        for (int i = 0; i < bytes.size(); ++i) {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            pixels[i] = static_cast<uint8_t>(seed >> 24);
        }
        weather_noise_ = ImageTexture::create_from_image(Image::create_from_data(256, 256, false, Image::FORMAT_L8, bytes));
    }
    cfg.instantiate();
    if (FileAccess::file_exists(kOverrides) && cfg->load(kOverrides) == OK)
        read_section(*cfg.ptr(), track, classic_);
}
void GodotScenePresentation::save_classic_profile() {
    using namespace godot;
    Ref<ConfigFile> cfg;
    cfg.instantiate();
    if (FileAccess::file_exists(kOverrides) && cfg->load(kOverrides) != OK) {
        classic_.status = "Could not read existing profiles";
        return;
    }
    const String track = String::utf8(enhanced_track_.c_str());
    for (auto table : {std::span<const ClassicParameter>(kClassicParameters),
                       std::span<const ClassicParameter>(kVfxParameters),
                       std::span<const ClassicParameter>(kGroundParameters)})
    for (auto field : table)
        cfg->set_value(track, field.key, classic_.*field.member);
    for (auto field : kClassicColours)
        cfg->set_value(track, field.key, colour(classic_.*field.member).to_html(false));
    for (auto table : {std::span<const ClassicSwitch>(kClassicSwitches),
                       std::span<const ClassicSwitch>(kVfxSwitches)})
    for (auto field : table)
        cfg->set_value(track, field.label, classic_.*field.member);
    cfg->set_value(track, "ao_quality", classic_.ao_quality);
    cfg->set_value(track, "filtering", classic_.filtering);
    cfg->set_value(track, "shadow_resolution", classic_.shadow_resolution);
    const String temporary = String(kOverrides) + ".tmp";
    classic_.status = cfg->save(temporary) == OK && DirAccess::rename_absolute(temporary,kOverrides) == OK
        ? "Track profile saved" : "Could not save track profile";
}

void GodotScenePresentation::configure_clouds(const godot::Ref<godot::ShaderMaterial>& mat) const {
    const auto& g = classic_;
    const float angle = g.wind_angle * .017453293f;
    mat->set_shader_parameter("cloud_layer", godot::Vector4(vfx_active() && g.clouds ? g.cloud_cover : 0.f,
        g.cloud_density, g.cloud_altitude, g.cloud_scale));
    mat->set_shader_parameter("weather_noise_map", weather_noise_);
    mat->set_shader_parameter("cloud_depth", g.cloud_thickness);
    mat->set_shader_parameter("march_steps", race_quality_.fog >= 2 ? 12 : 6);
    mat->set_shader_parameter("cloud_wind", godot::Vector2(std::cos(angle),std::sin(angle)) * g.wind_speed);
}
void GodotScenePresentation::bind_track_cover(const godot::Ref<godot::ShaderMaterial>& mat) const {
    mat->set_shader_parameter("has_cover",cover_texture_.is_valid());
    if (cover_texture_.is_valid()) {
        mat->set_shader_parameter("cover_bounds",cover_bounds_);
        mat->set_shader_parameter("cover_map",cover_texture_);
    }
}
void GodotScenePresentation::configure_cloud_shadow(const godot::Ref<godot::ShaderMaterial>& mat) const {
    const auto garage = mat->get_shader_parameter("vehicle_paint_garage");
    if (garage.get_type() == godot::Variant::BOOL)
        configure_vehicle_paint_lighting(mat, static_cast<bool>(garage));
    configure_clouds(mat);
    bind_track_cover(mat);
    bind_interior(mat);
    mat->set_shader_parameter("ground_course_bounds", ground_bounds_);
    mat->set_shader_parameter("ground_course_cells", ground_cells_);
    mat->set_shader_parameter("ground_course_lines", ground_lines_);
    mat->set_shader_parameter("ground_path_shape", ground_path_shape_);
    mat->set_shader_parameter("ground_edge_tint", ground_edge_tint_);
    mat->set_shader_parameter("ground_wear_tint", ground_wear_tint_);
    mat->set_shader_parameter("ground_layers", ground_layers_);
    mat->set_shader_parameter("tire_contacts", tire_contact_texture_);
    mat->set_shader_parameter("ground_grime_patch", ground_grime_patch_);
    mat->set_shader_parameter("ground_blend", godot::Vector4(classic_.ground_detail, classic_.ground_tiling,
        classic_.ground_macro, classic_.ground_wear));
    mat->set_shader_parameter("ground_finish", godot::Vector3(std::min(classic_.ground_rough_min, classic_.ground_rough_max),
        std::max(classic_.ground_rough_min, classic_.ground_rough_max), classic_.ground_contact));
    const auto indoor=colour(classic_.ambient_colour).srgb_to_linear() * (classic_.ambient ? classic_.indoor_fill : 0.f);
    mat->set_shader_parameter("indoor_ambient", indoor.linear_to_srgb());
    mat->set_shader_parameter("cloud_shadow_strength", vfx_active() && classic_.sunlight && classic_.cloud_shadows && classic_.clouds
        ? classic_.cloud_shade : 0.f);
    if (light_) mat->set_shader_parameter("weather_sun", light_->get_transform().basis.get_column(2).normalized());
    const godot::Ref<godot::ShaderMaterial> next = mat->get_next_pass();
    if (next.is_valid() && next->get_shader() == vehicle_glass_shader_)
        configure_cloud_shadow(next);
}
float GodotScenePresentation::sun_aperture() const {
    if (!light_ || ridge_samples_.size()!=64) return 1.f;
    const auto dir = light_->get_transform().basis.get_column(2).normalized();
    float nearest=1e20f, aperture=0.f;
    for (size_t i=0;i+2<sky_triangles_.size();i+=3) {
        const auto& a=sky_triangles_[i];
        const auto& b=sky_triangles_[i+1];
        const auto& c=sky_triangles_[i+2];
        const auto e=b.position-a.position, f=c.position-a.position, p=dir.cross(f);
        const float det=e.dot(p);
        if (std::abs(det)<1e-6f) continue;
        const auto t=-a.position, q=t.cross(e);
        const float u=t.dot(p)/det, v=dir.dot(q)/det, distance=f.dot(q)/det;
        if (u<0 || v<0 || u+v>1 || distance<=0 || distance>=nearest) continue;
        nearest=distance;
        const auto uv=a.uv*(1-u-v)+b.uv*u+c.uv*v;
        const float sample=64.f*(uv.x-std::floor(uv.x))-.5f;
        const int bin=static_cast<int>(std::floor(sample));
        const float ridge=std::lerp(float(ridge_samples_[(bin+64)%64]),float(ridge_samples_[(bin+65)%64]),
            sample-bin)/255.f;
        aperture=std::clamp((uv.y-ridge)/.025f,0.f,1.f);
    }
    return aperture*aperture*(3-2*aperture);
}

void GodotScenePresentation::update_classic_sky() {
    if (sky_material_.is_null()) return;
    const bool moving = vfx_active() && classic_.clouds && classic_.cloud_cover > 0;
    const auto& shader = moving ? cloud_sky_shader_ : still_sky_shader_;
    if (sky_.is_valid()) {
        const auto size = moving ? godot::Sky::RADIANCE_SIZE_64 : godot::Sky::RADIANCE_SIZE_256;
        if (sky_->get_radiance_size() != size) sky_->set_radiance_size(size);
    }
    if (sky_material_->get_shader() != shader) sky_material_->set_shader(shader);
    configure_clouds(sky_material_);
    sky_material_->set_shader_parameter("ridge_map", ridge_texture_);
    sky_material_->set_shader_parameter("ridge_enabled", ridge_texture_.is_valid());
    sky_material_->set_shader_parameter("solar_radius", classic_.solar_radius);
    sky_material_->set_shader_parameter("solar_halo", classic_.solar_halo);
    sky_material_->set_shader_parameter("ridge_debug", vfx_active() && classic_.ridge_debug);
    const bool active = classic_active();
    if (shaft_overlay_) {
        auto* shafts=godot::Object::cast_to<godot::ShaderMaterial>(shaft_overlay_->get_mesh()->surface_get_material(0).ptr());
        shafts->set_shader_parameter("sun_aperture",active ? sun_aperture() : 1.f);
    }
    sky_material_->set_shader_parameter("sky_tint", colour(classic_.sky_colour));
    sky_material_->set_shader_parameter("haze_tint", colour(classic_.fog_colour));
    sky_material_->set_shader_parameter("hemisphere", active);
    sky_material_->set_shader_parameter("scatter", active && classic_.atmosphere ? classic_.scattering : 0.f);
    sky_material_->set_shader_parameter("disk_energy", active && classic_.sunlight && classic_.sun_disc ? classic_.sun_intensity : 0.f);
}

void GodotScenePresentation::reset_classic_environment() {
    force_scene_config_=true;
    using namespace godot;
    viewport_->set_debug_draw(Viewport::DEBUG_DRAW_DISABLED);
    environment_->set_adjustment_enabled(false);
    environment_->set_tonemap_exposure(1);
    environment_->set_tonemapper(Environment::TONE_MAPPER_LINEAR);
    environment_->set_ambient_light_energy(1);
    environment_->set_ambient_light_sky_contribution(1);
    environment_->set_reflection_source(Environment::REFLECTION_SOURCE_BG);
    environment_->set_fog_density(.01f);
    environment_->set_fog_height_density(0);
    environment_->set_fog_aerial_perspective(0);
    environment_->set_glow_enabled(false);
    if (godot::RenderingServer::get_singleton()->get_current_rendering_method() == "forward_plus") {
        environment_->set_volumetric_fog_enabled(false);
        environment_->set_ssao_enabled(false);
    }
    light_->set_shadow(false);
    light_->set_param(Light3D::PARAM_SPECULAR, 1);
    if (weather_lights_) weather_lights_->call("disable");
    if (shaft_overlay_) shaft_overlay_->hide();
    if (tunnel_shafts_) {
        tunnel_shafts_->hide();
        godot::RenderingServer::get_singleton()->global_shader_parameter_set("tunnel_beam_source", godot::Vector3());
    }
}

void GodotScenePresentation::show_results_room(bool visible) {
    results_room_visible_ = visible;
    update_scene_bloom();
}

void GodotScenePresentation::update_scene_bloom() {
    if (environment_.is_null()) return;
    const int quality = graphics_settings_.enhanced.glow;
    const bool room = active_interior_ && active_interior_->variant >= 0;
    const bool enabled = graphics_settings_.pipeline == GraphicsPipeline::enhanced && quality > 0 &&
        (room || results_room_visible_ || (classic_active() && classic_.view == 0 && classic_.bloom));
    environment_->set_glow_enabled(enabled);
    if (!enabled) return;

    struct Profile { float intensity, threshold, spread; };
    // Match the fixture rig and the product on each stand.
    constexpr Profile rooms[]{
        {.15f,.58f,.32f}, // garage skylight
        {.09f,.50f,.12f}, // tire tread
        {.11f,1.04f,.16f}, // transmission
        {.13f,.27f,.17f}, // weapons
        {.10f,.68f,.15f}, // armor
        {.13f,.16f,.24f}, // recessed repair bay
        {.08f,.46f,.12f}, // paint inspection
    };
    Profile profile = room ? rooms[active_interior_->variant] :
        results_room_visible_ ? Profile{.14f,.42f,.27f} :
        Profile{classic_.bloom_intensity, classic_.bloom_threshold, classic_.bloom_spread};
    const bool station = !room && enhanced_track_ == "underground";
    if (station) {
        profile.intensity = std::min(profile.intensity, .07f);
        profile.threshold = std::max(profile.threshold, 1.1f);
        profile.spread = std::min(profile.spread, .12f);
    }
    environment_->set_glow_blend_mode(godot::Environment::GLOW_BLEND_MODE_ADDITIVE);
    environment_->set_glow_bloom(0.f);
    environment_->set_glow_hdr_bleed_threshold(profile.threshold);
    environment_->set_glow_hdr_bleed_scale(station ? 1.f : 1.8f);
    // Preserve small HDR lamps/solar highlights through the downsample chain.
    environment_->set_glow_hdr_luminance_cap(station ? 6.f : 12.f);
    const float scene_gain = room || results_room_visible_ ? 1.f : 2.2f;
    environment_->set_glow_intensity(profile.intensity * scene_gain * (quality == 2 ? 1.4f : 1.f));
    // The previous mostly first/second-level kernel stayed inside the bright
    // source. Give race highlights a visible halo without blooming dark surfaces.
    const float wide = profile.spread;
    const float levels[]{.08f*(1-wide), .24f*(1-wide), .68f*(1-wide), .40f*wide, .38f*wide, .22f*wide, 0.f};
    for (int level = 0; level < 7; ++level)
        environment_->set_glow_level(level, levels[level]);
}

void GodotScenePresentation::update_classic_environment() {
    using namespace godot;
    using RS = Viewport;
    const auto& g = classic_;
    const bool forward = godot::RenderingServer::get_singleton()->get_current_rendering_method() == "forward_plus";
    const bool direct = g.view != 5, indirect = g.view != 4;
    const bool beauty = g.view == 0;
    light_->set_rotation_degrees({g.sun_pitch,g.sun_yaw,0});
    light_->set_color(colour(g.sun_colour));
    if (tunnel_shafts_) {
        const auto sun = light_->get_transform().basis.get_column(2).normalized();
        tunnel_shafts_->set_visible(beauty && g.sunlight && g.shafts && g.atmosphere && sun.y > 0);
        tunnel_shaft_material_->set_shader_parameter("sun_direction",sun);
        const float energy = g.sun_intensity*g.shaft_energy*16.f;
        tunnel_shaft_material_->set_shader_parameter("intensity",energy);
        godot::RenderingServer::get_singleton()->global_shader_parameter_set("tunnel_beam_source",
            Vector3(sun.x,sun.z,beauty && g.sunlight && sun.y > 0 ? g.sun_intensity : 0.f));
    }
    light_->set_param(Light3D::PARAM_ENERGY, direct && g.sunlight ? g.sun_intensity : 0);
    light_->set_param(Light3D::PARAM_SPECULAR,.55f);
    light_->set_shadow(g.shadows && direct && g.sunlight);
    light_->set_shadow_mode(race_quality_.shadows == 2 ? DirectionalLight3D::SHADOW_PARALLEL_4_SPLITS :
                           DirectionalLight3D::SHADOW_PARALLEL_2_SPLITS);
    light_->set_blend_splits(true);
    light_->set_param(Light3D::PARAM_SHADOW_MAX_DISTANCE,g.shadow_distance);
    light_->set_param(Light3D::PARAM_SHADOW_BLUR,g.shadow_softness);
    // Long, nearly grazing road triangles need enough receiver separation for
    // the filtered cascade taps to agree even as the camera crosses a shadow texel.
    light_->set_param(Light3D::PARAM_SHADOW_BIAS,.10f);
    light_->set_param(Light3D::PARAM_SHADOW_NORMAL_BIAS,1.20f);
    godot::RenderingServer::get_singleton()->directional_shadow_atlas_set_size(g.shadow_resolution,false);
    godot::RenderingServer::get_singleton()->directional_soft_shadow_filter_set_quality(
        g.shadow_softness == 0 ? godot::RenderingServer::SHADOW_QUALITY_HARD
        : race_quality_.shadows == 2 ? godot::RenderingServer::SHADOW_QUALITY_SOFT_LOW
                                    : godot::RenderingServer::SHADOW_QUALITY_SOFT_VERY_LOW);
    godot::RenderingServer::get_singleton()->positional_soft_shadow_filter_set_quality(
        race_quality_.local_lights == 2 ? godot::RenderingServer::SHADOW_QUALITY_SOFT_LOW
                                      : godot::RenderingServer::SHADOW_QUALITY_SOFT_VERY_LOW);
    environment_->set_ambient_source(indirect && g.ambient ? Environment::AMBIENT_SOURCE_SKY : Environment::AMBIENT_SOURCE_DISABLED);
    environment_->set_ambient_light_color(colour(g.ambient_colour));
    environment_->set_ambient_light_sky_contribution(.70f);
    environment_->set_ambient_light_energy(g.ambient_intensity);
    environment_->set_reflection_source(indirect && g.reflections ? Environment::REFLECTION_SOURCE_SKY : Environment::REFLECTION_SOURCE_DISABLED);
    environment_->set_fog_mode(Environment::FOG_MODE_EXPONENTIAL);
    const bool mist = beauty && g.atmosphere && g.height_fog && g.mist_depth > 0 && g.height_density > 0;
    const bool volume = forward && vfx_active() && mist;
    const bool height_fallback = mist && !volume;
    environment_->set_fog_enabled(beauty && ((g.distance_fog && g.fog_density > 0) || height_fallback));
    environment_->set_fog_density(g.distance_fog ? g.fog_density : 0);
    environment_->set_fog_height(g.fog_height);
    environment_->set_fog_height_density(height_fallback ? g.height_density : 0);
    environment_->set_fog_light_color(colour(g.fog_colour));
    environment_->set_fog_aerial_perspective(0);
    environment_->set_fog_sky_affect(0);
    environment_->set_tonemapper(g.tonemap && beauty ? Environment::TONE_MAPPER_ACES : Environment::TONE_MAPPER_LINEAR);
    environment_->set_tonemap_exposure(beauty && g.tonemap ? g.exposure : 1.f);
    environment_->set_adjustment_enabled(beauty && g.grading);
    environment_->set_adjustment_contrast(g.contrast);
    environment_->set_adjustment_saturation(g.saturation);
    update_scene_bloom();
    if (station_skylight_) {
        station_skylight_->set("enabled", classic_active());
        station_skylight_->set("ray_quality", beauty && g.shafts && g.atmosphere ? race_quality_.shafts : 0);
    }
    if (forward) {
        environment_->set_ssao_enabled((g.occlusion && indirect) || g.view == 7);
        environment_->set_ssao_radius(g.ao_radius);
        environment_->set_ssao_intensity(g.ao_intensity);
        environment_->set_ssao_direct_light_affect(.08f);
        godot::RenderingServer::get_singleton()->environment_set_ssao_quality(static_cast<godot::RenderingServer::EnvironmentSSAOQuality>(g.ao_quality),true,.5f,2,35,90);
        // Weather and smoke share one lighting/integration grid. Lamps illuminate
        // existing density and cannot add extra fog when several cars overlap.
        // Ground mist is low-frequency and temporally filtered. Match its froxel
        // budget to atmosphere quality instead of the engine's 160x64 default.
        godot::RenderingServer::get_singleton()->environment_set_volumetric_fog_volume_size(
            race_quality_.fog >= 2 ? 96 : uses_froxel_smoke() ? 80 : 64,
            race_quality_.fog >= 2 ? 64 : 48);
        environment_->set_volumetric_fog_enabled(volume || (uses_froxel_smoke() && has_visible_smoke()));
        environment_->set_volumetric_fog_length(80.f);
        environment_->set_volumetric_fog_density(0.f);
        environment_->set_volumetric_fog_anisotropy(.22f);
        environment_->set_volumetric_fog_albedo(colour(g.fog_colour));
        environment_->set_volumetric_fog_sky_affect(.05f);
        environment_->set_volumetric_fog_ambient_inject(uses_froxel_smoke() ? .35f : 0.f);
        environment_->set_volumetric_fog_temporal_reprojection_amount(.75f);
    }
    RS::DebugDraw draw = RS::DEBUG_DRAW_DISABLED;
    if (g.view == 2) draw = RS::DEBUG_DRAW_UNSHADED;
    if (g.view == 3) draw = RS::DEBUG_DRAW_NORMAL_BUFFER;
    if (g.view == 6) draw = RS::DEBUG_DRAW_PSSM_SPLITS;
    if (g.view == 7) draw = RS::DEBUG_DRAW_SSAO;
    viewport_->set_debug_draw(draw);
    update_classic_sky();
    for (const auto& [id, mat] : materials_) configure_cloud_shadow(mat);
    for (const auto& [id, entry] : instance_color_materials_) configure_cloud_shadow(entry.material);
    if (shaft_overlay_) {
        shaft_overlay_->set_visible(beauty && g.atmosphere && g.sunlight && g.scattering > 0);
        auto* shader = Object::cast_to<ShaderMaterial>(shaft_overlay_->get_mesh()->surface_get_material(0).ptr());
        shader->set_shader_parameter("sun_dir",light_->get_transform().basis.get_column(2).normalized());
        shader->set_shader_parameter("sun_color",colour(g.sun_colour));
        const bool modern = classic_active() && g.vfx;
        configure_clouds(shader);
        const float shafts = (modern ? g.shafts : race_quality_.shafts > 0) && g.atmosphere
            ? (modern ? g.shaft_energy : g.scattering*.35f) : 0.f;
        const float glare = modern && g.glare ? g.glare_energy : 0.f;
        const float lens = modern && g.flare ? g.glare_energy*.22f : 0.f;
        shaft_overlay_->set_visible(beauty && g.sunlight && g.sun_disc &&
                                    (shafts+glare+lens > 0));
        shader->set_shader_parameter("sun_energy",g.sun_intensity);
        shader->set_shader_parameter("solar_radius",g.solar_radius);
        shader->set_shader_parameter("glare_radius",g.glare_radius);
        shader->set_shader_parameter("glare",glare);
        shader->set_shader_parameter("lens",lens);
        shader->set_shader_parameter("intensity",shafts);
        shader->set_shader_parameter("ray_samples",race_quality_.shafts == 2 ? 64 : 40);
        shaft_overlay_->call("configure_rays",shafts > 0.f);
    }
    if (weather_lights_) {
        godot::Dictionary settings;
        for (auto field : kVfxParameters) settings[field.key] = g.*field.member;
        for (auto field : kVfxSwitches) settings[field.label] = g.*field.member;
        settings["mist_density"] = volume ? g.height_density : 0.f;
        settings["mist_height"] = g.fog_height;
        settings["mist_depth"] = g.mist_depth;
        settings["mist_colour"] = colour(g.fog_colour);
        settings["mist_noise"] = weather_noise_;
        settings["froxel_smoke"] = uses_froxel_smoke();
        settings["fog_density"] = g.distance_fog ? g.fog_density : 0.f;
        settings["active"] = classic_active() && g.vfx && g.view == 0;
        settings["fire_budget"] = wants_effect_lights() ? (race_quality_.shadows == 2 ? 8 : 4) : 0;
        settings["budget"] = race_quality_.local_lights * 2;
        settings["sun_visible"] = g.sunlight && g.sun_disc;
        settings["solar_radius"] = g.solar_radius;
        weather_lights_->call("configure", settings, light_, shaft_overlay_);
    }
}

void GodotScenePresentation::sync_classic_controls() {
    using namespace godot;
    scene_state();
    if (enhanced_track_.empty() || environment_.is_null()) return;
    if (classic_.open_material_lab) {
        classic_.open_material_lab = false;
        if (material_lab_) material_lab_->call("open_lab");
    }
    if (classic_.reload) {
        const auto prior = classic_;
        classic_ = {};
        classic_.enhanced = prior.enhanced;
        classic_.track = prior.track;
        classic_.view = prior.view;
        load_classic_profile();
        classic_.changed = true;
        classic_.status = "Track profile reloaded";
    }
    if (classic_.changed) {
        classic_.changed = false;
        const bool active = classic_active();
        const auto filtering = active ? classic_.filtering : int(graphics_settings_.texture_filtering);
        if (last_classic_active_ != active || applied_filtering_ != filtering) {
            viewport_->set_anisotropic_filtering_level(static_cast<Viewport::AnisotropicFiltering>(filtering));
            if (last_classic_active_ != active)
                for (const auto& [id, settings] : surface_settings_)
                    material_shader_sources_.at(id) = surface_shader(settings, active);
            refresh_surface_shaders();
            applied_filtering_ = filtering;
        }
        if (last_classic_active_ != active)
            for (auto id : static_instances_) set_track_shadow_casting({id},active);
        if (active) {
            configure_enhanced_lighting(scene_settings_.far_distance,true);
            if (interiors_.contains(0)) activate_interior(&interiors_.at(0));
        } else if (last_classic_active_) {
            activate_interior(nullptr);
            reset_classic_environment();
            configure_scene(scene_settings_);
            update_classic_sky();
        }
        update_particle_materials();
        last_classic_active_ = active;
    }
    if (classic_.save) {
        classic_.save = false;
        save_classic_profile();
    }
}
} // namespace roadwars
