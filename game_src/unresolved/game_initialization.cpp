#include "game_src/unresolved/game_initialization.hpp"

#include <cmath>
#include <algorithm>
#include <charconv>
#include <limits>
#include <utility>

namespace roadwars {
namespace {

bool is_resource_segment(const std::string& value) {
    return !value.empty() && value != "." && value != ".." &&
           value.find_first_of("/\\:\r\n") == std::string::npos &&
           value.find('\0') == std::string::npos;
}

Result required_number(const Configuration& config, const char* section, const char* key,
                       float& value, std::string& error) {
    const auto result = config.number(section, key, value);
    if (result != Result::ok) {
        error = std::string("Missing or invalid initialization value: [") + section + "] " + key;
    }
    return result;
}

Result load_config(ResourceStore& resources, const std::string& path, Configuration& config,
                   std::string& error) {
    const auto result = config.load(resources, path);
    if (result != Result::ok)
        error = "Could not load initialization configuration: " + path;
    return result;
}

} // namespace

namespace {
void normalize_startup_renderer(OriginalStartupSettings& settings) {
    if (settings.reference_rasterizer != 0 || settings.rgb_software != 0)
        settings.hardware = 0;
}
} // namespace

// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004db487
Result load_original_startup_settings(const Configuration& config, OriginalStartupSettings& output,
                                      std::string& error) {
    using Integer = std::int32_t OriginalStartupSettings::*;
    using Scalar = float OriginalStartupSettings::*;
    constexpr std::pair<const char*, Integer> integers[] = {
        {"LANGUAGE", &OriginalStartupSettings::language},
        {"DEBUG", &OriginalStartupSettings::debug},
        {"DD_DEVICE_ID", &OriginalStartupSettings::direct_draw_device_id},
        {"FULLSCREEN", &OriginalStartupSettings::fullscreen},
        {"ENUMERATEDIRECTDRAW", &OriginalStartupSettings::enumerate_direct_draw},
        {"REFERENCERASTERIZER", &OriginalStartupSettings::reference_rasterizer},
        {"RGBSOFTWARE", &OriginalStartupSettings::rgb_software},
        {"HARDWARE", &OriginalStartupSettings::hardware},
        {"SCREENX", &OriginalStartupSettings::screen_width},
        {"SCREENY", &OriginalStartupSettings::screen_height},
        {"BPP", &OriginalStartupSettings::bits_per_pixel},
        {"VIEWPORTLEFT", &OriginalStartupSettings::viewport_left},
        {"VIEWPORTTOP", &OriginalStartupSettings::viewport_top},
        {"VIEWPORTRIGHT", &OriginalStartupSettings::viewport_right},
        {"VIEWPORTBOTTOM", &OriginalStartupSettings::viewport_bottom},
        {"BUFFERCOUNT", &OriginalStartupSettings::buffer_count},
        {"3DNOW", &OriginalStartupSettings::amd_3dnow},
        {"PLAYMUSICFROMCD", &OriginalStartupSettings::play_music_from_cd},
        {"SPECULAR", &OriginalStartupSettings::specular},
        {"DITHER", &OriginalStartupSettings::dither},
        {"MANUALTRANSMISSION", &OriginalStartupSettings::manual_transmission},
        {"LOWRES", &OriginalStartupSettings::low_resolution},
        {"DIFFICULTY_LEVEL", &OriginalStartupSettings::difficulty},
        {"SOUNDCHANNELS", &OriginalStartupSettings::sound_channels},
        {"USE3DSOUNDHARDWARE", &OriginalStartupSettings::use_3d_sound_hardware},
        {"JOYSTICKENABLED", &OriginalStartupSettings::joystick_enabled},
        {"COCKPIT_IN_HARDWARE", &OriginalStartupSettings::cockpit_in_hardware},
        {"JOYSTICKDEADZONE", &OriginalStartupSettings::joystick_deadzone},
        {"STEERING_SENSITIVITY_PCT", &OriginalStartupSettings::steering_sensitivity_percent},
        {"CHEAT_MOREMONEY", &OriginalStartupSettings::cheat_more_money},
        {"CHEAT_CHARACTERS", &OriginalStartupSettings::cheat_characters},
        {"CHEAT_TRACKS", &OriginalStartupSettings::cheat_tracks},
        {"CHEAT_WEAPONS", &OriginalStartupSettings::cheat_weapons},
        {"USE_DIRECTPLAY_PROTOCOL", &OriginalStartupSettings::use_directplay_protocol},
        {"ENVIRONMENT_MAPPING", &OriginalStartupSettings::environment_mapping},
        {"CAR_DETAIL", &OriginalStartupSettings::car_detail}};
    constexpr std::pair<const char*, Scalar> scalars[] = {
        {"VIEWDISTANCE", &OriginalStartupSettings::view_distance},
        {"MUSIC", &OriginalStartupSettings::music},
        {"SFX", &OriginalStartupSettings::effects},
        {"VIEWDISTANCESCALAR", &OriginalStartupSettings::view_distance_scalar},
        {"INGAMEMUSIC", &OriginalStartupSettings::in_game_music},
        {"SPECIAL_EFFECTS_SCALAR", &OriginalStartupSettings::special_effects_scalar},
        {"SKIDMARK_SCALAR", &OriginalStartupSettings::skidmark_scalar}};
    auto settings = output;
    for (const auto& [key, member] : integers) {
        const auto text = config.value("ROADWARS", key);
        if (text.empty())
            continue;
        std::int32_t value{};
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) {
            error = "Invalid integer startup setting: " + std::string(key);
            return Result::invalid_argument;
        }
        settings.*member = value;
    }
    for (const auto& [key, member] : scalars) {
        if (config.value("ROADWARS", key).empty())
            continue;
        float value{};
        if (config.number("ROADWARS", key, value) != Result::ok) {
            error = "Invalid scalar startup setting: " + std::string(key);
            return Result::invalid_argument;
        }
        settings.*member = value;
    }
    settings.runtime_sound_flag = 0;
    settings.runtime_network_flag = 0;
    normalize_startup_renderer(settings);
    output = settings;
    error.clear();
    return Result::ok;
}

// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004db487
void apply_original_startup_settings(const OriginalStartupSettings& supplied,
                                     OriginalStartupSettings& output) {
    const auto joystick_enabled = output.joystick_enabled;
    output = supplied;
    output.joystick_enabled = joystick_enabled;
    normalize_startup_renderer(output);
}

// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0045f847
Result load_initialization_localization(ResourceStore& resources, std::string_view table,
                                        std::vector<std::byte>& output, std::string& error) {
    constexpr std::size_t kMaxBytes = 8 * 1024 * 1024;
    if (table.empty() || table.size() > 128 ||
        !std::all_of(table.begin(), table.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                   (c >= '0' && c <= '9') || c == '_' || c == ' ';
        })) {
        error = "Invalid localization table name";
        return Result::invalid_argument;
    }
    const auto base = "Localization/" + std::string(table);
    std::vector<std::byte> bytes;
    const auto source_result = resources.read_loose(base + ".txt", bytes);
    if (source_result == Result::ok) {
        if (bytes.empty() || bytes.size() > kMaxBytes) {
            error = "Malformed or oversized localization source: " + base + ".txt";
            return Result::invalid_argument;
        }
        std::vector<std::byte> encoded;
        encoded.reserve(bytes.size());
        for (std::size_t at = 0; at < bytes.size(); ++at) {
            auto value = std::to_integer<unsigned>(bytes[at]);
            if (value == 0x1a)
                break; // The observed source stream uses Windows CRT text mode.
            if (value == '\r' && at + 1 < bytes.size() && bytes[at + 1] == std::byte{'\n'}) {
                value = '\n';
                ++at;
            }
            if (value != 0)
                value = (value - 1) & 255;
            // The original output stream is text mode too (mode "w" at 006172a0).
            if (value == '\n')
                encoded.push_back(std::byte{'\r'});
            encoded.push_back(static_cast<std::byte>(value));
            if (encoded.size() > kMaxBytes) {
                error = "Encoded localization source exceeds its byte limit";
                return Result::invalid_argument;
            }
        }
        if (encoded.empty()) {
            error = "Empty localization source: " + base + ".txt";
            return Result::invalid_argument;
        }
        output = std::move(encoded);
        error.clear();
        return Result::ok;
    }
    if (source_result != Result::not_found) {
        error = "Cannot read localization source: " + base + ".txt";
        return source_result;
    }
    const auto result = resources.read(base + ".bin", bytes);
    if (result != Result::ok || bytes.empty() || bytes.size() > kMaxBytes) {
        error = "Cannot read bounded localization table: " + base + ".bin";
        return result == Result::ok ? Result::invalid_argument : result;
    }
    output = std::move(bytes);
    error.clear();
    return Result::ok;
}

// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:0045c8ab
// Partial host adaptation: this implements shared data plus explicit test-profile
// selection. Original window/device creation, audio, menu and failure dialogs are
// not this function and must not be counted as recovered by this successful path.
Result initialize_test_game(ResourceStore& resources, const BootOptions& options,
                            InitializedGame& output, std::string& error) {
    error.clear();
    if (!is_resource_segment(options.track) || !is_resource_segment(options.vehicle)) {
        error = "Track and vehicle must be individual installation-directory names";
        return Result::invalid_argument;
    }

    InitializedGame initialized;
    initialized.options = options;
    auto result = load_config(resources, "Ini/RoadWars.ini", initialized.global_config, error);
    if (result != Result::ok)
        return result;

    float width{}, height{}, fullscreen{}, language{};
    for (const auto& item :
         {std::pair{"SCREENX", &width}, std::pair{"SCREENY", &height},
          std::pair{"FULLSCREEN", &fullscreen}, std::pair{"LANGUAGE", &language}}) {
        result =
            required_number(initialized.global_config, "ROADWARS", item.first, *item.second, error);
        if (result != Result::ok)
            return result;
    }
    if (width < 1 || width > 32768 || height < 1 || height > 32768 || std::floor(width) != width ||
        std::floor(height) != height || std::floor(fullscreen) != fullscreen ||
        std::floor(language) != language || language < 0 ||
        language > std::numeric_limits<std::int16_t>::max()) {
        error = "Invalid original display or language settings";
        return Result::invalid_argument;
    }
    initialized.display = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
                           fullscreen != 0, static_cast<std::int32_t>(language)};
    result = load_original_startup_settings(initialized.global_config, initialized.startup, error);
    if (result != Result::ok)
        return result;

    // 0045c8ab prepares both tables before device creation. Source conversion is
    // recovered, but remains in memory instead of deleting installation files.
    result = load_initialization_localization(resources, "Garage", initialized.garage_localization,
                                               error);
    if (result != Result::ok)
        return result;
    result = load_initialization_localization(resources, "GarageDescriptions",
                                               initialized.garage_descriptions, error);
    if (result != Result::ok)
        return result;

    // The original reaches resource/menu selection through 004ab60d. The test
    // profile explicitly supplies that selection; it does not fabricate a menu.
    result = load_config(resources, "Cars/" + options.vehicle + "/Data/Data.ini",
                         initialized.vehicle_config, error);
    if (result != Result::ok)
        return result;
    result = load_config(resources, "Tracks/" + options.track + "/World/Data.ini",
                         initialized.track_config, error);
    if (result != Result::ok)
        return result;
    result =
        load_config(resources, "Tracks/Shared/Data.ini", initialized.track_shared_config, error);
    if (result != Result::ok)
        return result;

    // Commit only after every required shared/test data dependency succeeds.
    output = std::move(initialized);
    return Result::ok;
}

} // namespace roadwars
