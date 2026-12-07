#pragma once
#include <array>
#include <string>

namespace roadwars {
// Presentation controls only. The renderer owns one editable profile per loaded track.
struct ClassicGraphics {
    std::string track;
    bool enhanced{}, sunlight{true}, ambient{true}, shadows{true}, occlusion{true};
    bool atmosphere{true}, distance_fog{true}, height_fog{true}, reflections{true};
    bool tonemap{true}, bloom{true}, grading{true}, sun_disc{true};
    int view{}, filtering{3}, shadow_resolution{2048}, ao_quality{2};
    float sun_pitch{-35}, sun_yaw{45}, sun_intensity{1.2f}, ambient_intensity{.65f};
    float fog_density{.001f}, fog_height{2}, height_density{}, mist_depth{}, scattering{.1f};
    float shadow_distance{90}, shadow_softness{1}, exposure{1}, contrast{1}, saturation{1};
    float bloom_intensity{.12f}, bloom_threshold{1.12f}, bloom_spread{.25f};
    float ao_radius{.55f}, ao_intensity{.65f};
    bool vfx{true};
    bool soft_particles{true};
    bool lit_particles{true};
    bool coronas{true};
    bool projection{true};
    bool flare{false};
    bool glare{true};
    bool shafts{true};
    bool clouds{true};
    bool cloud_shadows{true};
    float soft_range{0.48f};
    float particle_light{0.7f};
    float particle_range{170.0f};
    float corona_energy{1.25f};
    float corona_angle{0.002f};
    float corona_range{155.0f};
    float headlight_energy{2.5f};
    float glare_energy{0.06f};
    float glare_radius{0.2f}; // Angular radius in radians, independent of viewport aspect.
    float shaft_energy{0.045f};
    float cloud_cover{0.3f};
    float cloud_density{0.34f};
    float cloud_altitude{420.0f};
    float cloud_scale{300.0f};
    float wind_angle{35.0f};
    float wind_speed{1.4f};
    bool ridge_debug{};
    float solar_radius{0.010f}, solar_halo{0.14f}, cloud_thickness{140.f};
    float ground_detail{.18f}, ground_tiling{.52f}, ground_macro{.10f}, ground_wear{.34f};
    float ground_rough_min{.58f}, ground_rough_max{.86f}, ground_contact{.42f};
    float indoor_fill{.34f};
    float beam_density{}, fire_energy{1.f};
    float cloud_shade{0.14f};
    using RGB = std::array<float, 3>;
    RGB sun_colour{1,.94f,.85f}, ambient_colour{.65f,.71f,.78f}, sky_colour{.55f,.68f,.82f};
    RGB fog_colour{.66f,.72f,.77f};
    bool changed{}, save{}, reload{}, open_material_lab{};
    std::string status;
};
struct ClassicParameter {
    const char* key;
    float ClassicGraphics::*member;
    float low, high;
};
inline constexpr ClassicParameter kGroundParameters[]{
    {"ground_detail", &ClassicGraphics::ground_detail, 0, 1},
    {"ground_tiling", &ClassicGraphics::ground_tiling, .1f, 3.f},
    {"ground_macro", &ClassicGraphics::ground_macro, 0, .65f},
    {"ground_wear", &ClassicGraphics::ground_wear, 0, 1},
    {"ground_rough_min", &ClassicGraphics::ground_rough_min, .12f, 1},
    {"ground_rough_max", &ClassicGraphics::ground_rough_max, .12f, 1},
    {"ground_contact", &ClassicGraphics::ground_contact, 0, 1},
};
inline constexpr ClassicParameter kClassicParameters[]{
    {"sun_pitch", &ClassicGraphics::sun_pitch, -89, -1},
    {"sun_yaw", &ClassicGraphics::sun_yaw, -180, 180},
    {"sun_intensity", &ClassicGraphics::sun_intensity, 0, 4},
    {"ambient_intensity", &ClassicGraphics::ambient_intensity, 0, 2},
    {"fog_density", &ClassicGraphics::fog_density, 0, .03f},
    {"fog_height", &ClassicGraphics::fog_height, -100, 150},
    {"mist_depth", &ClassicGraphics::mist_depth, 0, 30},
    {"height_density", &ClassicGraphics::height_density, 0, .08f},
    {"scattering", &ClassicGraphics::scattering, 0, .6f},
    {"shadow_distance", &ClassicGraphics::shadow_distance, 15, 350},
    {"shadow_softness", &ClassicGraphics::shadow_softness, 0, 3},
    {"exposure", &ClassicGraphics::exposure, .4f, 2},
    {"contrast", &ClassicGraphics::contrast, .75f, 1.25f},
    {"saturation", &ClassicGraphics::saturation, .5f, 1.4f},
    {"bloom_threshold", &ClassicGraphics::bloom_threshold, .1f, 2.f},
    {"bloom_spread", &ClassicGraphics::bloom_spread, 0.f, 1.f},
    {"bloom_intensity", &ClassicGraphics::bloom_intensity, 0, .5f},
    {"ao_radius", &ClassicGraphics::ao_radius, .1f, 2},
    {"ao_intensity", &ClassicGraphics::ao_intensity, 0, 2},
};
inline constexpr ClassicParameter kVfxParameters[]{
    {"solar_radius", &ClassicGraphics::solar_radius, .003f, .06f},
    {"solar_halo", &ClassicGraphics::solar_halo, 0.f, .8f},
    {"cloud_thickness", &ClassicGraphics::cloud_thickness, 30.f, 350.f},
    {"indoor_fill", &ClassicGraphics::indoor_fill, 0.f, 1.f},
    {"beam_density", &ClassicGraphics::beam_density, 0.f, .12f},
    {"fire_energy", &ClassicGraphics::fire_energy, 0.f, 3.f},
    {"soft_range", &ClassicGraphics::soft_range, 0.05f, 2.0f},
    {"particle_light", &ClassicGraphics::particle_light, 0.0f, 1.0f},
    {"particle_range", &ClassicGraphics::particle_range, 30.0f, 400.0f},
    {"corona_energy", &ClassicGraphics::corona_energy, 0.0f, 4.0f},
    {"corona_angle", &ClassicGraphics::corona_angle, 0.0f, 0.012f},
    {"corona_range", &ClassicGraphics::corona_range, 15.0f, 400.0f},
    {"headlight_energy", &ClassicGraphics::headlight_energy, 0.0f, 8.0f},
    {"glare_energy", &ClassicGraphics::glare_energy, 0.0f, 1.5f},
    {"glare_radius", &ClassicGraphics::glare_radius, 0.04f, 0.65f},
    {"shaft_energy", &ClassicGraphics::shaft_energy, 0.0f, 0.3f},
    {"cloud_cover", &ClassicGraphics::cloud_cover, 0.0f, 1.0f},
    {"cloud_density", &ClassicGraphics::cloud_density, 0.0f, 1.0f},
    {"cloud_altitude", &ClassicGraphics::cloud_altitude, 80.0f, 1000.0f},
    {"cloud_scale", &ClassicGraphics::cloud_scale, 50.0f, 1000.0f},
    {"wind_angle", &ClassicGraphics::wind_angle, -180.0f, 180.0f},
    {"wind_speed", &ClassicGraphics::wind_speed, 0.0f, 12.0f},
    {"cloud_shade", &ClassicGraphics::cloud_shade, 0.0f, 0.5f},
};
struct ClassicColour { const char* key; ClassicGraphics::RGB ClassicGraphics::*member; };
inline constexpr ClassicColour kClassicColours[]{
    {"sun_colour", &ClassicGraphics::sun_colour},
    {"ambient_colour", &ClassicGraphics::ambient_colour},
    {"sky_colour", &ClassicGraphics::sky_colour},
    {"fog_colour", &ClassicGraphics::fog_colour},
};
struct ClassicSwitch { const char* label; bool ClassicGraphics::*member; };
inline constexpr ClassicSwitch kClassicSwitches[]{
    {"Directional sunlight", &ClassicGraphics::sunlight},
    {"Environment lighting", &ClassicGraphics::ambient},
    {"Shadows", &ClassicGraphics::shadows},
    {"Ambient occlusion", &ClassicGraphics::occlusion},
    {"Atmospheric scattering", &ClassicGraphics::atmosphere},
    {"Distance fog", &ClassicGraphics::distance_fog},
    {"Height fog", &ClassicGraphics::height_fog},
    {"Environment reflections", &ClassicGraphics::reflections},
    {"HDR tone mapping", &ClassicGraphics::tonemap},
    {"Bloom", &ClassicGraphics::bloom},
    {"Colour grading", &ClassicGraphics::grading},
};
inline constexpr ClassicSwitch kVfxSwitches[]{
    {"Show sky aperture", &ClassicGraphics::ridge_debug},
    {"Enhanced VFX", &ClassicGraphics::vfx},
    {"Soft particles", &ClassicGraphics::soft_particles},
    {"Particle lighting", &ClassicGraphics::lit_particles},
    {"Enhanced coronas", &ClassicGraphics::coronas},
    {"Headlight projection", &ClassicGraphics::projection},
    {"Lens flare", &ClassicGraphics::flare},
    {"Sun glare", &ClassicGraphics::glare},
    {"Sun shafts", &ClassicGraphics::shafts},
    {"Procedural clouds", &ClassicGraphics::clouds},
    {"Cloud shadows", &ClassicGraphics::cloud_shadows},
};
} // namespace roadwars
