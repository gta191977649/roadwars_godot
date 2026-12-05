#include "platform/godot/rendering/server_renderer.hpp"
#include "track_environments.hpp"
#include <godot_cpp/classes/config_file.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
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
    for (auto field : kClassicParameters) {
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
    for (auto field : kClassicSwitches)
        boolean(field.label, g.*field.member);
    boolean("sun_disc", g.sun_disc);
    integer("filtering", g.filtering, 0, 4);
    integer("ao_quality", g.ao_quality, 0, 4);
    integer("shadow_resolution", g.shadow_resolution, 512, 8192);
}
} // namespace
void ServerRenderer::load_classic_profile() {
    using namespace godot;
    constexpr int distances[]{35, 90, 160}, resolutions[]{1024, 2048, 4096};
    classic_.shadow_distance = distances[race_quality_.shadows];
    classic_.shadow_resolution = resolutions[race_quality_.shadows];
    classic_.ao_quality = race_quality_.shadows;
    classic_.occlusion = race_quality_.shadows > 0;
    classic_.distance_fog = classic_.height_fog = race_quality_.fog > 0;
    classic_.bloom = race_quality_.glow > 0;
    const String track = String::utf8(enhanced_track_.c_str());
    Ref<ConfigFile> cfg;
    cfg.instantiate();
    if (cfg->parse(kTrackEnvironments) == OK)
        read_section(*cfg.ptr(), track, classic_);
    cfg.instantiate();
    if (FileAccess::file_exists(kOverrides) && cfg->load(kOverrides) == OK)
        read_section(*cfg.ptr(), track, classic_);
}
void ServerRenderer::save_classic_profile() {
    using namespace godot;
    Ref<ConfigFile> cfg;
    cfg.instantiate();
    if (FileAccess::file_exists(kOverrides) && cfg->load(kOverrides) != OK) {
        classic_.status = "Could not read existing profiles";
        return;
    }
    const String track = String::utf8(enhanced_track_.c_str());
    for (auto field : kClassicParameters)
        cfg->set_value(track, field.key, classic_.*field.member);
    for (auto field : kClassicColours)
        cfg->set_value(track, field.key, colour(classic_.*field.member).to_html(false));
    for (auto field : kClassicSwitches)
        cfg->set_value(track, field.label, classic_.*field.member);
    cfg->set_value(track, "ao_quality", classic_.ao_quality);
    cfg->set_value(track, "filtering", classic_.filtering);
    cfg->set_value(track, "shadow_resolution", classic_.shadow_resolution);
    const String temporary = String(kOverrides) + ".tmp";
    classic_.status = cfg->save(temporary) == OK && DirAccess::rename_absolute(temporary,kOverrides) == OK
        ? "Track profile saved" : "Could not save track profile";
}

void ServerRenderer::update_classic_sky() {
    if (sky_material_.is_null()) return;
    const bool active = classic_active();
    sky_material_->set_shader_parameter("sky_tint", colour(classic_.sky_colour));
    sky_material_->set_shader_parameter("haze_tint", colour(classic_.fog_colour));
    sky_material_->set_shader_parameter("hemisphere", active);
    sky_material_->set_shader_parameter("scatter", active && classic_.atmosphere ? classic_.scattering : 0.f);
    sky_material_->set_shader_parameter("disk_energy", active && classic_.sunlight && classic_.sun_disc ? classic_.sun_intensity : 0.f);
}

void ServerRenderer::reset_classic_environment() {
    using namespace godot;
    server_->viewport_set_debug_draw(viewport_, RenderingServer::VIEWPORT_DEBUG_DRAW_DISABLED);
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
    if (server_->get_current_rendering_method() == "forward_plus") {
        environment_->set_volumetric_fog_enabled(false);
        environment_->set_ssao_enabled(false);
    }
    light_->set_shadow(false);
    light_->set_param(Light3D::PARAM_SPECULAR, 1);
    if (shaft_overlay_) shaft_overlay_->hide();
    for (auto* lamp : local_lights_) lamp->hide();
}

void ServerRenderer::update_classic_environment() {
    using namespace godot;
    using RS = RenderingServer;
    const auto& g = classic_;
    const bool forward = server_->get_current_rendering_method() == "forward_plus";
    const bool direct = g.view != 5, indirect = g.view != 4;
    const bool beauty = g.view == 0;
    light_->set_rotation_degrees({g.sun_pitch,g.sun_yaw,0});
    light_->set_color(colour(g.sun_colour));
    light_->set_param(Light3D::PARAM_ENERGY, direct && g.sunlight ? g.sun_intensity : 0);
    light_->set_param(Light3D::PARAM_SPECULAR,.55f);
    light_->set_shadow(g.shadows && direct && g.sunlight);
    light_->set_shadow_mode(race_quality_.shadows == 2 ? DirectionalLight3D::SHADOW_PARALLEL_4_SPLITS :
                           DirectionalLight3D::SHADOW_PARALLEL_2_SPLITS);
    light_->set_blend_splits(true);
    light_->set_param(Light3D::PARAM_SHADOW_MAX_DISTANCE,g.shadow_distance);
    light_->set_param(Light3D::PARAM_SHADOW_BLUR,g.shadow_softness);
    light_->set_param(Light3D::PARAM_SHADOW_BIAS,.025f);
    light_->set_param(Light3D::PARAM_SHADOW_NORMAL_BIAS,.65f);
    server_->directional_shadow_atlas_set_size(g.shadow_resolution,false);
    server_->directional_soft_shadow_filter_set_quality(g.shadow_softness == 0 ? RS::SHADOW_QUALITY_HARD : RS::SHADOW_QUALITY_SOFT_LOW);
    environment_->set_ambient_source(indirect && g.ambient ? Environment::AMBIENT_SOURCE_SKY : Environment::AMBIENT_SOURCE_DISABLED);
    environment_->set_ambient_light_color(colour(g.ambient_colour));
    environment_->set_ambient_light_sky_contribution(.70f);
    environment_->set_ambient_light_energy(g.ambient_intensity);
    environment_->set_reflection_source(indirect && g.reflections ? Environment::REFLECTION_SOURCE_SKY : Environment::REFLECTION_SOURCE_DISABLED);
    environment_->set_fog_mode(Environment::FOG_MODE_EXPONENTIAL);
    environment_->set_fog_enabled(beauty && (g.distance_fog || g.height_fog));
    environment_->set_fog_density(g.distance_fog ? g.fog_density : 0);
    environment_->set_fog_height(g.fog_height);
    environment_->set_fog_height_density(g.height_fog ? g.height_density : 0);
    environment_->set_fog_light_color(colour(g.fog_colour));
    environment_->set_fog_aerial_perspective(g.atmosphere ? .18f : 0);
    environment_->set_fog_sky_affect(0);
    environment_->set_tonemapper(g.tonemap && beauty ? Environment::TONE_MAPPER_ACES : Environment::TONE_MAPPER_LINEAR);
    environment_->set_tonemap_exposure(beauty && g.tonemap ? g.exposure : 1.f);
    environment_->set_adjustment_enabled(beauty && g.grading);
    environment_->set_adjustment_contrast(g.contrast);
    environment_->set_adjustment_saturation(g.saturation);
    environment_->set_glow_enabled(beauty && g.bloom);
    environment_->set_glow_intensity(g.bloom_intensity);
    if (forward) {
        environment_->set_ssao_enabled((g.occlusion && indirect) || g.view == 7);
        environment_->set_ssao_radius(g.ao_radius);
        environment_->set_ssao_intensity(g.ao_intensity);
        environment_->set_ssao_direct_light_affect(.08f);
        server_->environment_set_ssao_quality(static_cast<RS::EnvironmentSSAOQuality>(g.ao_quality),true,.5f,2,35,90);
        environment_->set_volumetric_fog_enabled(beauty && g.atmosphere && race_quality_.shafts);
        environment_->set_volumetric_fog_length(80.f);
        environment_->set_volumetric_fog_density(g.scattering*.012f);
        environment_->set_volumetric_fog_anisotropy(.65f);
        environment_->set_volumetric_fog_albedo(colour(g.fog_colour));
        environment_->set_volumetric_fog_sky_affect(.05f);
    }
    RS::ViewportDebugDraw draw = RS::VIEWPORT_DEBUG_DRAW_DISABLED;
    if (g.view == 2) draw = RS::VIEWPORT_DEBUG_DRAW_UNSHADED;
    if (g.view == 3) draw = RS::VIEWPORT_DEBUG_DRAW_NORMAL_BUFFER;
    if (g.view == 6) draw = RS::VIEWPORT_DEBUG_DRAW_PSSM_SPLITS;
    if (g.view == 7) draw = RS::VIEWPORT_DEBUG_DRAW_SSAO;
    server_->viewport_set_debug_draw(viewport_, draw);
    update_classic_sky();
    if (shaft_overlay_) {
        shaft_overlay_->set_visible(beauty && g.atmosphere && g.sunlight && g.scattering > 0);
        auto* shader = Object::cast_to<ShaderMaterial>(shaft_overlay_->get_mesh()->surface_get_material(0).ptr());
        shader->set_shader_parameter("sun_dir",light_->get_transform().basis.get_column(2).normalized());
        shader->set_shader_parameter("sun_color",colour(g.sun_colour));
        shader->set_shader_parameter("intensity",g.scattering*.35f);
    }
    for (auto* lamp : local_lights_) {
        lamp->set_color(colour(g.lamp_colour));
        if (auto* beam = Object::cast_to<MeshInstance3D>(lamp->get_child_count() ? lamp->get_child(0) : nullptr)) {
            beam->set_visible(beauty && g.atmosphere);
            auto* shader = Object::cast_to<ShaderMaterial>(beam->get_mesh()->surface_get_material(0).ptr());
            shader->set_shader_parameter("lamp_color",colour(g.lamp_colour));
        }
    }
    update_local_lights(camera_pose_.current.origin);
}

void ServerRenderer::sync_classic_controls() {
    using namespace godot;
    if (enhanced_track_.empty() || environment_.is_null()) return;
    if (classic_.changed) {
        classic_.changed = false;
        const bool active = classic_active();
        const auto filtering = active ? classic_.filtering : int(graphics_settings_.texture_filtering);
        if (last_classic_active_ != active || applied_filtering_ != filtering) {
            server_->viewport_set_anisotropic_filtering_level(viewport_,static_cast<RenderingServer::ViewportAnisotropicFiltering>(filtering));
            if (last_classic_active_ != active)
                for (const auto& [id, settings] : surface_settings_)
                    material_shader_sources_.at(id) = surface_shader(settings, active);
            refresh_surface_shaders();
            applied_filtering_ = filtering;
        }
        if (active) {
            configure_enhanced_lighting(scene_settings_.far_distance,true);
        } else if (last_classic_active_) {
            reset_classic_environment();
            configure_scene(scene_settings_);
            update_classic_sky();
        }
        last_classic_active_ = active;
    }
    if (classic_.save) {
        classic_.save = false;
        save_classic_profile();
    }
}
} // namespace roadwars
