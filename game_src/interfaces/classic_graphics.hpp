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
    float fog_density{.001f}, fog_height{2}, height_density{.004f}, scattering{.1f};
    float shadow_distance{90}, shadow_softness{1}, exposure{1}, contrast{1}, saturation{1};
    float bloom_intensity{.12f}, ao_radius{.55f}, ao_intensity{.65f};
    using RGB = std::array<float, 3>;
    RGB sun_colour{1,.94f,.85f}, ambient_colour{.65f,.71f,.78f}, sky_colour{.55f,.68f,.82f};
    RGB fog_colour{.66f,.72f,.77f}, lamp_colour{1,.8f,.6f};
    bool changed{}, save{};
    std::string status;
};
struct ClassicParameter {
    const char* key;
    float ClassicGraphics::*member;
    float low, high;
};
inline constexpr ClassicParameter kClassicParameters[]{
    {"sun_pitch", &ClassicGraphics::sun_pitch, -89, -1},
    {"sun_yaw", &ClassicGraphics::sun_yaw, -180, 180},
    {"sun_intensity", &ClassicGraphics::sun_intensity, 0, 4},
    {"ambient_intensity", &ClassicGraphics::ambient_intensity, 0, 2},
    {"fog_density", &ClassicGraphics::fog_density, 0, .03f},
    {"fog_height", &ClassicGraphics::fog_height, -100, 150},
    {"height_density", &ClassicGraphics::height_density, 0, .08f},
    {"scattering", &ClassicGraphics::scattering, 0, .6f},
    {"shadow_distance", &ClassicGraphics::shadow_distance, 15, 350},
    {"shadow_softness", &ClassicGraphics::shadow_softness, 0, 3},
    {"exposure", &ClassicGraphics::exposure, .4f, 2},
    {"contrast", &ClassicGraphics::contrast, .75f, 1.25f},
    {"saturation", &ClassicGraphics::saturation, .5f, 1.4f},
    {"bloom_intensity", &ClassicGraphics::bloom_intensity, 0, .5f},
    {"ao_radius", &ClassicGraphics::ao_radius, .1f, 2},
    {"ao_intensity", &ClassicGraphics::ao_intensity, 0, 2},
};
struct ClassicColour { const char* key; ClassicGraphics::RGB ClassicGraphics::*member; };
inline constexpr ClassicColour kClassicColours[]{
    {"sun_colour", &ClassicGraphics::sun_colour},
    {"ambient_colour", &ClassicGraphics::ambient_colour},
    {"sky_colour", &ClassicGraphics::sky_colour},
    {"fog_colour", &ClassicGraphics::fog_colour},
    {"lamp_colour", &ClassicGraphics::lamp_colour},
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
} // namespace roadwars
