#include "platform/debug/track_viewer.hpp"
#include "platform/godot/extension/graphics_settings_adapter.hpp"
#include "platform/godot/rendering/godot_scene_presentation.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <span>
#include <stdexcept>

namespace roadwars {
namespace {
constexpr float kDegrees = 57.29577951308232f;
const ClassicParameter& parameter(float ClassicGraphics::* member) {
    for (const auto table : {std::span<const ClassicParameter>(kClassicParameters),
                             std::span<const ClassicParameter>(kVfxParameters),
                             std::span<const ClassicParameter>(kGroundParameters)})
        for (const auto& field : table)
            if (field.member == member)
                return field;
    throw std::logic_error("Missing shared graphics parameter");
}
} // namespace

void TrackViewerController::reset_graphics() {
    begin_edit();
    const auto old_profile = renderer_.classic_controls();
    const bool pipeline = enhanced();
    auto settings = graphics_.current_settings();
    settings.enhanced = baseline_quality_.enhanced;
    settings.aa = baseline_quality_.aa;
    settings.render_scale = baseline_quality_.render_scale;
    settings.texture_quality = baseline_quality_.texture_quality;
    settings.texture_filtering = baseline_quality_.texture_filtering;
    settings.car_detail = baseline_quality_.car_detail;
    settings.tree_shader = baseline_quality_.tree_shader;
    if (graphics_.apply_live(settings) != Result::ok) {
        status_ = graphics_.last_error();
        edit_before_.clear();
        return;
    }
    renderer_.classic_controls() = baseline_profile_;
    renderer_.classic_controls().enhanced = pipeline;
    renderer_.classic_controls().track = document_.track;
    if (!switch_pipeline(pipeline)) {
        renderer_.classic_controls() = old_profile;
        renderer_.classic_controls().changed = true;
        renderer_.sync_classic_controls();
    }
    end_edit();
    status_ = "Graphics reset to the race/track baseline; camera and layout preserved.";
}

void TrackViewerController::draw_graphics_controls() {
    auto& g = renderer_.classic_controls();
    const auto before = serialize();
    const auto record = [&](const char* key) {
        const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        godot::Array value;
        value.push_back((a.x + b.x) * .5f);
        value.push_back((a.y + b.y) * .5f);
        ui_positions_[key] = value;
    };
    const auto edited = [&] {
        if (ImGui::IsItemActivated() && edit_before_.is_empty())
            edit_before_ = before;
        if (ImGui::IsItemDeactivatedAfterEdit())
            end_edit();
    };
    const auto label = [](const char* value) {
        ImGui::TextUnformatted(value);
        ImGui::SetNextItemWidth(-1);
    };
    const auto slider = [&](const char* name, float ClassicGraphics::* member,
                            bool angular = false) {
        const auto& field = parameter(member);
        ImGui::PushID(field.key);
        label(name);
        float value = g.*member * (angular ? kDegrees : 1.f);
        if (ImGui::SliderFloat("##value", &value, field.low * (angular ? kDegrees : 1.f),
                               field.high * (angular ? kDegrees : 1.f),
                               angular ? "%.2f deg" : "%.3f", ImGuiSliderFlags_AlwaysClamp)) {
            g.*member = std::clamp(value / (angular ? kDegrees : 1.f), field.low, field.high);
            g.changed = true;
        }
        record(field.key);
        edited();
        ImGui::PopID();
    };
    const auto toggle = [&](const char* name, bool ClassicGraphics::* member) {
        if (ImGui::Checkbox(name, &(g.*member))) {
            g.changed = true;
            remember(before);
        }
        record(name);
    };
    const auto colour = [&](const char* name, ClassicGraphics::RGB ClassicGraphics::* member) {
        label(name);
        ImGui::PushID(name);
        g.changed |= ImGui::ColorEdit3("##colour", (g.*member).data());
        edited();
        ImGui::PopID();
    };

    ImGui::TextWrapped("Race profile: %s", document_.track.c_str());
    ImGui::TextDisabled("%s  |  FOV %.1f degrees", enhanced() ? "Enhanced" : "Original",
                        document_.fov);
    if (ImGui::Button("Reset graphics to baseline", ImVec2(-1, 0)))
        reset_graphics();
    record("reset_graphics");
    ImGui::TextWrapped("Live changes are saved with layouts.");
    ImGui::TextDisabled("(?) FOV and sun size");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Changing FOV changes the sun's apparent screen size. Match the race FOV "
                          "to compare the same angular radius.");
    if (!enhanced())
        ImGui::TextWrapped("Switch to Enhanced to preview its lighting and optical effects.");
    if (!ImGui::BeginTabBar("Graphics categories"))
        return;
    if (ImGui::BeginTabItem("Effects")) {
        const bool sun_open =
            ImGui::CollapsingHeader("Sun and lighting", ImGuiTreeNodeFlags_DefaultOpen);
        record("sun_section");
        if (sun_open) {
            slider("Sun angular radius", &ClassicGraphics::solar_radius, true);
            slider("Sun halo", &ClassicGraphics::solar_halo);
            toggle("Show sun disc", &ClassicGraphics::sun_disc);
            toggle("Directional sunlight", &ClassicGraphics::sunlight);
            slider("Sun intensity", &ClassicGraphics::sun_intensity);
            slider("Sun yaw", &ClassicGraphics::sun_yaw);
            slider("Sun pitch", &ClassicGraphics::sun_pitch);
            colour("Sun colour", &ClassicGraphics::sun_colour);
            toggle("Environment lighting", &ClassicGraphics::ambient);
            slider("Ambient intensity", &ClassicGraphics::ambient_intensity);
            colour("Ambient colour", &ClassicGraphics::ambient_colour);
            colour("Sky colour", &ClassicGraphics::sky_colour);
            toggle("Atmospheric scattering", &ClassicGraphics::atmosphere);
            slider("Scattering", &ClassicGraphics::scattering);
        }
        const bool bloom_open = ImGui::CollapsingHeader("Bloom and colour");
        record("bloom_section");
        if (bloom_open) {
            if (graphics_.current_settings().enhanced.glow == 0)
                ImGui::TextWrapped(
                    "Bloom quality is off. Choose Balanced or Cinematic in Quality.");
            toggle("Bloom", &ClassicGraphics::bloom);
            slider("Bloom intensity", &ClassicGraphics::bloom_intensity);
            slider("Bloom threshold", &ClassicGraphics::bloom_threshold);
            slider("Bloom spread", &ClassicGraphics::bloom_spread);
            toggle("HDR tone mapping", &ClassicGraphics::tonemap);
            slider("Exposure", &ClassicGraphics::exposure);
            toggle("Colour grading", &ClassicGraphics::grading);
            slider("Contrast", &ClassicGraphics::contrast);
            slider("Saturation", &ClassicGraphics::saturation);
        }
        const bool shafts_open = ImGui::CollapsingHeader("Sun shafts and glare");
        record("shaft_section");
        if (shafts_open) {
            if (!g.atmosphere || !g.sunlight || !g.sun_disc || !g.vfx)
                ImGui::TextWrapped(
                    "Sun shafts require sunlight, atmosphere, the sun disc and Enhanced VFX.");
            toggle("Enhanced VFX", &ClassicGraphics::vfx);
            toggle("Sun shafts", &ClassicGraphics::shafts);
            slider("Sun shaft intensity", &ClassicGraphics::shaft_energy);
            toggle("Sun glare", &ClassicGraphics::glare);
            slider("Glare intensity", &ClassicGraphics::glare_energy);
            slider("Glare angular radius", &ClassicGraphics::glare_radius, true);
            toggle("Lens flare", &ClassicGraphics::flare);
            slider("Interior light fill", &ClassicGraphics::indoor_fill);
            slider("Interior beam density", &ClassicGraphics::beam_density);
        }
        if (ImGui::CollapsingHeader("Fog and clouds")) {
            toggle("Distance fog", &ClassicGraphics::distance_fog);
            slider("Distance fog density", &ClassicGraphics::fog_density);
            toggle("Height fog", &ClassicGraphics::height_fog);
            slider("Height fog density", &ClassicGraphics::height_density);
            slider("Fog height", &ClassicGraphics::fog_height);
            slider("Mist depth", &ClassicGraphics::mist_depth);
            colour("Fog colour", &ClassicGraphics::fog_colour);
            toggle("Procedural clouds", &ClassicGraphics::clouds);
            slider("Cloud cover", &ClassicGraphics::cloud_cover);
            slider("Cloud density", &ClassicGraphics::cloud_density);
            slider("Cloud altitude", &ClassicGraphics::cloud_altitude);
            slider("Cloud scale", &ClassicGraphics::cloud_scale);
            slider("Cloud thickness", &ClassicGraphics::cloud_thickness);
            toggle("Cloud shadows", &ClassicGraphics::cloud_shadows);
            slider("Cloud shadow strength", &ClassicGraphics::cloud_shade);
            slider("Wind direction", &ClassicGraphics::wind_angle);
            slider("Wind speed", &ClassicGraphics::wind_speed);
        }
        if (ImGui::CollapsingHeader("Shadows and occlusion")) {
            toggle("Shadows", &ClassicGraphics::shadows);
            slider("Shadow distance", &ClassicGraphics::shadow_distance);
            slider("Shadow softness", &ClassicGraphics::shadow_softness);
            label("Shadow resolution");
            if (ImGui::BeginCombo("##shadow_resolution",
                                  std::to_string(g.shadow_resolution).c_str())) {
                for (const auto value : {512, 1024, 2048, 4096, 8192})
                    if (ImGui::Selectable(std::to_string(value).c_str(),
                                          value == g.shadow_resolution)) {
                        g.shadow_resolution = value;
                        g.changed = true;
                        remember(before);
                    }
                ImGui::EndCombo();
            }
            toggle("Ambient occlusion", &ClassicGraphics::occlusion);
            slider("AO radius", &ClassicGraphics::ao_radius);
            slider("AO intensity", &ClassicGraphics::ao_intensity);
            label("AO quality");
            if (ImGui::SliderInt("##ao_quality", &g.ao_quality, 0, 4))
                g.changed = true;
            edited();
            toggle("Environment reflections", &ClassicGraphics::reflections);
        }
        if (ImGui::CollapsingHeader("Ground detail")) {
            slider("Detail albedo strength", &ClassicGraphics::ground_detail);
            slider("Detail repeats per metre", &ClassicGraphics::ground_tiling);
            slider("Macro variation", &ClassicGraphics::ground_macro);
            slider("Wear strength", &ClassicGraphics::ground_wear);
            slider("Compacted roughness", &ClassicGraphics::ground_rough_min);
            slider("Loose roughness", &ClassicGraphics::ground_rough_max);
            g.ground_rough_max = std::max(g.ground_rough_min, g.ground_rough_max);
            slider("Contact darkening", &ClassicGraphics::ground_contact);
        }
        if (ImGui::CollapsingHeader("Particles and headlights")) {
            toggle("Soft particles", &ClassicGraphics::soft_particles);
            slider("Particle soft range", &ClassicGraphics::soft_range);
            toggle("Particle lighting", &ClassicGraphics::lit_particles);
            slider("Particle light strength", &ClassicGraphics::particle_light);
            slider("Particle draw distance", &ClassicGraphics::particle_range);
            toggle("Enhanced coronas", &ClassicGraphics::coronas);
            slider("Corona energy", &ClassicGraphics::corona_energy);
            slider("Corona angular radius", &ClassicGraphics::corona_angle, true);
            slider("Corona range", &ClassicGraphics::corona_range);
            toggle("Headlight projection", &ClassicGraphics::projection);
            slider("Headlight energy", &ClassicGraphics::headlight_energy);
            slider("Fire light energy", &ClassicGraphics::fire_energy);
        }
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Quality")) {
        auto settings = graphics_.current_settings();
        bool changed = false;
        bool filtering_changed = false;
        int preset = settings.enhanced == EnhancedQuality::preset(settings.enhanced.shadows)
                         ? settings.enhanced.shadows
                         : 3;
        constexpr const char* presets[]{"Performance", "Balanced", "Cinematic", "Custom"};
        label("Enhanced preset");
        if (ImGui::Combo("##preset", &preset, presets, 4) && preset < 3) {
            settings.enhanced = EnhancedQuality::preset(preset);
            changed = true;
        }
        constexpr const char* levels[]{"Performance", "Balanced", "Cinematic"};
        const auto quality = [&](const char* name, int& value) {
            label(name);
            ImGui::PushID(name);
            changed |= ImGui::Combo("##quality", &value, levels, 3);
            ImGui::PopID();
        };
        quality("Shadow / particle quality", settings.enhanced.shadows);
        quality("Local lights", settings.enhanced.local_lights);
        quality("Fog / clouds", settings.enhanced.fog);
        quality("Bloom quality", settings.enhanced.glow);
        quality("Sun shaft samples", settings.enhanced.shafts);
        label("Anti-aliasing");
        constexpr const char* aa_names[]{"Off", "FXAA", "MSAA 2x", "MSAA 4x", "MSAA 8x"};
        if (ImGui::BeginCombo("##aa", aa_names[int(settings.aa)])) {
            for (const auto aa : graphics_.capabilities().anti_aliasing)
                if (ImGui::Selectable(aa_names[int(aa)], aa == settings.aa)) {
                    settings.aa = aa;
                    changed = true;
                }
            ImGui::EndCombo();
        }
        label("3D render scale");
        changed |= ImGui::SliderFloat("##render_scale", &settings.render_scale, .5f, 1.f, "%.2fx");
        label("Texture quality");
        constexpr const char* textures[]{"High", "Medium", "Low"};
        int texture = int(settings.texture_quality);
        if (ImGui::Combo("##texture", &texture, textures, 3)) {
            settings.texture_quality = static_cast<TextureQuality>(texture);
            changed = true;
        }
        label("Texture filtering");
        constexpr const char* filters[]{"Linear", "Anisotropic 2x", "Anisotropic 4x",
                                        "Anisotropic 8x", "Anisotropic 16x"};
        int filtering = enhanced() ? g.filtering : int(settings.texture_filtering);
        if (ImGui::Combo("##filtering", &filtering, filters, 5)) {
            settings.texture_filtering = static_cast<TextureFiltering>(filtering);
            changed = true;
            filtering_changed = true;
        }
        label("Vehicle detail");
        constexpr const char* details[]{"Low", "Medium", "High"};
        changed |= ImGui::Combo("##detail", &settings.car_detail, details, 3);
        changed |= ImGui::Checkbox("Animated foliage", &settings.tree_shader);
        if (changed) {
            if (graphics_.apply_live(settings) == Result::ok) {
                if (filtering_changed)
                    g.filtering = filtering;
                g.changed = true;
                remember(before);
            } else
                status_ = graphics_.last_error();
        }
        ImGui::TextWrapped(
            "Resolution, image scale and anti-aliasing are shared by both comparison images.");
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("Scene")) {
        ImGui::Checkbox("Play environment", &playing_);
        label("Scene time (seconds)");
        float seconds = static_cast<float>(document_.seconds);
        if (ImGui::DragFloat("##seconds", &seconds, .1f, 0, 86400, "%.2f",
                             ImGuiSliderFlags_AlwaysClamp)) {
            world_->set_track_preview_time(seconds);
            document_.seconds = seconds;
        }
        toggle("Show sky aperture debug", &ClassicGraphics::ridge_debug);
        ImGui::TextWrapped("Comparisons freeze the same track, cloud, water and foliage time.");
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}
} // namespace roadwars
