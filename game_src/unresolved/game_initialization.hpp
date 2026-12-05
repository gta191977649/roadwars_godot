#pragma once

#include "game_src/unresolved/resource_store.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace roadwars {

// New test-entry options, not an original binary structure or menu selection.
struct BootOptions {
    std::string track;
    std::string vehicle;
};

struct OriginalDisplaySettings {
    std::uint32_t width{};
    std::uint32_t height{};
    bool fullscreen{};
    std::int32_t language{};
};

// Named portable values copied by 004db487; this is not a serialized original object.
struct OriginalStartupSettings {
    std::int32_t language{}, debug{}, direct_draw_device_id{}, fullscreen{};
    std::int32_t enumerate_direct_draw{}, reference_rasterizer{}, rgb_software{}, hardware{};
    float view_distance{};
    std::int32_t screen_width{}, screen_height{}, bits_per_pixel{};
    std::int32_t viewport_left{}, viewport_top{}, viewport_right{}, viewport_bottom{};
    std::int32_t buffer_count{}, amd_3dnow{}, play_music_from_cd{};
    float music{}, effects{};
    std::int32_t specular{}, dither{}, manual_transmission{}, low_resolution{}, difficulty{};
    std::int32_t sound_channels{}, use_3d_sound_hardware{};
    // Original +944 and +974 are reset in the configuration branch; meaning unresolved.
    std::int32_t runtime_sound_flag{}, joystick_enabled{}, cockpit_in_hardware{};
    float view_distance_scalar{}, in_game_music{};
    std::int32_t joystick_deadzone{}, steering_sensitivity_percent{};
    std::int32_t cheat_more_money{}, cheat_characters{}, cheat_tracks{}, cheat_weapons{};
    std::int32_t use_directplay_protocol{}, runtime_network_flag{};
    float special_effects_scalar{}, skidmark_scalar{};
    std::int32_t environment_mapping{}, car_detail{};
    bool operator==(const OriginalStartupSettings&) const = default;
};

// Missing fields retain their previous values, matching the original accessors.
// Malformed present values fail transactionally at the portable format boundary.
Result load_original_startup_settings(const Configuration&, OriginalStartupSettings&,
                                      std::string& error);
// The observed caller-supplied branch does not replace joystick_enabled.
void apply_original_startup_settings(const OriginalStartupSettings& supplied,
                                     OriginalStartupSettings& output);

// Converts a present loose TXT source in memory before trying the original BIN.
// Original conversion deleted TXT and rewrote BIN; this read-only port does neither.
Result load_initialization_localization(ResourceStore&, std::string_view table,
                                        std::vector<std::byte>&, std::string& error);

struct InitializedGame {
    BootOptions options;
    OriginalDisplaySettings display;
    OriginalStartupSettings startup;
    Configuration global_config;
    Configuration vehicle_config;
    Configuration track_config;
    Configuration track_shared_config;
    // Prepared encoded tables, shared with the portable frontend localization decoder.
    std::vector<std::byte> garage_localization;
    std::vector<std::byte> garage_descriptions;
};

// Shared data initialization for the test profile. Window, device and audio
// capabilities are supplied by the host, not emulated here.
Result initialize_test_game(ResourceStore& resources, const BootOptions& options,
                            InitializedGame& output, std::string& error);

} // namespace roadwars
