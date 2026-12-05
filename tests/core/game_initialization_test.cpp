#include "game_src/unresolved/game_initialization.hpp"
#include "game_src/unresolved/frontend_localization.hpp"

#include <map>
#include <stdexcept>
#include <string>

using namespace roadwars;

namespace {
void require(bool condition) {
    if (!condition)
        throw std::runtime_error("Shared initialization contract failed");
}

class MemoryReader final : public ResourceReader {
  public:
    std::map<std::string, std::vector<std::byte>> files;
    std::map<std::string, Result> failures;

    void text(const std::string& path, const std::string& content, bool encoded = false) {
        auto& bytes = files[path];
        bytes.clear();
        for (unsigned char value : content) {
            bytes.push_back(static_cast<std::byte>(encoded ? (value + 1) & 255 : value));
        }
    }

    Result read(std::string_view path, std::vector<std::byte>& output) override {
        if (const auto failure = failures.find(std::string(path)); failure != failures.end())
            return failure->second;
        auto found = files.find(std::string(path));
        if (found == files.end())
            return Result::not_found;
        output = found->second;
        return Result::ok;
    }
};

void install_fixture(MemoryReader& reader) {
    reader.text("Ini/RoadWars.ini",
                "[ROADWARS]\nSCREENX=640\nSCREENY=480\nFULLSCREEN=0\nLANGUAGE=0\n");
    reader.text("Ini/RoadWars.pse",
                "[ROADWARS]\nSCREENX=1280\nSCREENY=720\nFULLSCREEN=1\nLANGUAGE=2\n", true);
    reader.text("Localization/Garage.bin", "opaque garage table");
    reader.text("Localization/GarageDescriptions.bin", "opaque garage descriptions");
    reader.text("Cars/Animal/Data/Data.pse", "[METRICS]\nMASS(LBS)=3080\n", true);
    reader.text("Tracks/Dark Forest/World/Data.pse", "[DATA]\nVIEWDISTANCE(M)=400\n", true);
    reader.text("Tracks/Shared/Data.pse", "[INFO]\nTEST=1\n", true);
}
} // namespace

void startup_settings_test() {
    MemoryReader reader;
    ResourceStore resources(reader);
    reader.text("Settings.ini", "[ROADWARS]\nDD_DEVICE_ID=16777217\nSCREENX=1024\nSCREENY=768\n"
                "HARDWARE=1\nRGBSOFTWARE=0\nREFERENCERASTERIZER=0\nJOYSTICKENABLED=1\n"
                "VIEWPORTLEFT=3\nVIEWPORTTOP=7\nVIEWPORTRIGHT=900\nVIEWPORTBOTTOM=700\n"
                "BPP=16\nBUFFERCOUNT=2\nMANUALTRANSMISSION=1\nDIFFICULTY_LEVEL=2\n"
                "JOYSTICKDEADZONE=15\nSTEERING_SENSITIVITY_PCT=65\nSOUNDCHANNELS=24\n"
                "USE3DSOUNDHARDWARE=1\nCHEAT_MOREMONEY=1\nCHEAT_CHARACTERS=1\n"
                "CHEAT_TRACKS=1\nCHEAT_WEAPONS=1\nUSE_DIRECTPLAY_PROTOCOL=1\n"
                "VIEWDISTANCE=300\nVIEWDISTANCESCALAR=0.75\nSPECIAL_EFFECTS_SCALAR=0.66\n"
                "SKIDMARK_SCALAR=0.33\nMUSIC=0.4\nSFX=0.8\nINGAMEMUSIC=0.6\n");
    Configuration config;
    require(config.load(resources, "Settings.ini") == Result::ok);
    OriginalStartupSettings settings;
    settings.language = 5; // Absent keys preserve their original prior values.
    settings.runtime_sound_flag = settings.runtime_network_flag = 9;
    std::string error;
    require(load_original_startup_settings(config, settings, error) == Result::ok);
    require(settings.direct_draw_device_id == 16777217 && settings.screen_width == 1024 &&
            settings.screen_height == 768 && settings.language == 5 && settings.hardware == 1);
    require(settings.viewport_left == 3 && settings.viewport_top == 7 &&
            settings.viewport_right == 900 && settings.viewport_bottom == 700 &&
            settings.bits_per_pixel == 16 && settings.buffer_count == 2);
    require(settings.manual_transmission == 1 && settings.difficulty == 2 &&
            settings.joystick_enabled == 1 && settings.joystick_deadzone == 15 &&
            settings.steering_sensitivity_percent == 65 && settings.sound_channels == 24);
    require(settings.use_3d_sound_hardware == 1 && settings.cheat_more_money == 1 &&
            settings.cheat_characters == 1 && settings.cheat_tracks == 1 &&
            settings.cheat_weapons == 1 && settings.use_directplay_protocol == 1);
    require(settings.view_distance == 300 && settings.view_distance_scalar == .75f &&
            settings.special_effects_scalar == .66f && settings.skidmark_scalar == .33f &&
            settings.music == .4f && settings.effects == .8f && settings.in_game_music == .6f);
    require(settings.runtime_sound_flag == 0 && settings.runtime_network_flag == 0);
    reader.text("Settings.ini", "[ROADWARS]\nRGBSOFTWARE=1\nHARDWARE=1\n");
    require(config.load(resources, "Settings.ini") == Result::ok);
    require(load_original_startup_settings(config, settings, error) == Result::ok &&
            settings.hardware == 0);
    reader.text("Settings.ini", "[ROADWARS]\nREFERENCERASTERIZER=1\nRGBSOFTWARE=0\nHARDWARE=1\n");
    require(config.load(resources, "Settings.ini") == Result::ok);
    require(load_original_startup_settings(config, settings, error) == Result::ok &&
            settings.hardware == 0);
    const auto before = settings;
    for (const auto malformed : {"SCREENX=2147483648", "BUFFERCOUNT=1.5", "MUSIC=nan"}) {
        reader.text("Settings.ini", "[ROADWARS]\n" + std::string(malformed) + "\n");
        require(config.load(resources, "Settings.ini") == Result::ok);
        require(load_original_startup_settings(config, settings, error) == Result::invalid_argument);
        require(settings == before);
    }
    auto supplied = before;
    supplied.joystick_enabled = 0;
    supplied.reference_rasterizer = supplied.rgb_software = 0;
    supplied.hardware = 1;
    supplied.runtime_sound_flag = 12;
    supplied.runtime_network_flag = 34;
    apply_original_startup_settings(supplied, settings);
    supplied.joystick_enabled = before.joystick_enabled;
    require(settings == supplied); // Supplied branch preserves joystick, copies runtime flags.
    supplied.rgb_software = 1;
    apply_original_startup_settings(supplied, settings);
    require(settings.hardware == 0 && settings.runtime_sound_flag == 12 &&
            settings.runtime_network_flag == 34);
}

std::vector<std::byte> localization_bytes(std::string_view text) {
    std::vector<std::byte> bytes;
    for (unsigned char value : text)
        bytes.push_back(static_cast<std::byte>((value - 1) & 255));
    return bytes;
}
void initialization_localization_test() {
    MemoryReader reader;
    ResourceStore resources(reader);
    reader.text("Localization/Misc.txt", "KEY\t\"FRESH\"\r\n");
    reader.files["Localization/Misc.bin"] = localization_bytes("KEY\tSTALE\n");
    const auto original_files = reader.files;
    FrontendLocalization table;
    std::string error, output;
    require(table.load(resources, "Misc", error) == Result::ok);
    require(table.lookup("KEY", 1, output) == Result::ok && output == "FRESH");
    require(reader.files == original_files); // No TXT deletion or BIN cache write.
    reader.files.erase("Localization/Misc.txt");
    require(table.load(resources, "Misc", error) == Result::ok);
    require(table.lookup("KEY", 1, output) == Result::ok && output == "STALE");
    reader.text("Localization/Misc.txt", "");
    require(table.load(resources, "Misc", error) == Result::invalid_argument);
    require(table.lookup("KEY", 1, output) == Result::ok && output == "STALE");
    reader.failures["Localization/Misc.txt"] = Result::unavailable;
    require(table.load(resources, "Misc", error) == Result::unavailable);
    reader.failures.clear();
    reader.text("Localization/Misc.txt", std::string("A\0B\vC\r\nD\x1aIGNORE", 15));
    std::vector<std::byte> encoded;
    require(load_initialization_localization(resources, "Misc", encoded, error) == Result::ok);
    require(encoded == std::vector<std::byte>({std::byte{64}, std::byte{0}, std::byte{65},
            std::byte{13}, std::byte{10}, std::byte{66}, std::byte{9}, std::byte{67}}));
    require(load_initialization_localization(resources, "../Misc", encoded, error) ==
            Result::invalid_argument);

    // fopen-based TXT probing must bypass archived TXT, while BIN keeps archive priority.
    reader.files.erase("Localization/Misc.txt");
    auto& archive = reader.files["Data.pak"];
    auto& index = reader.files["Data.pkh"];
    const auto word = [&](std::uint32_t value) {
        for (int byte = 0; byte < 4; ++byte)
            index.push_back(static_cast<std::byte>((value >> (byte * 8)) & 255));
    };
    const auto entry = [&](std::string_view name, const std::vector<std::byte>& bytes) {
        word(static_cast<std::uint32_t>(name.size() + 1));
        for (unsigned char value : name)
            index.push_back(static_cast<std::byte>((value + 1) & 255));
        index.push_back(std::byte{});
        word(static_cast<std::uint32_t>(archive.size()));
        word(0);
        word(static_cast<std::uint32_t>(bytes.size()));
        archive.insert(archive.end(), bytes.begin(), bytes.end());
    };
    entry("Localization/Misc.bin", localization_bytes("KEY\tARCHIVE\n"));
    std::vector<std::byte> archived_source;
    for (unsigned char value : std::string_view("KEY\tWRONG ARCHIVED SOURCE\n"))
        archived_source.push_back(static_cast<std::byte>(value));
    entry("Localization/Misc.txt", archived_source);
    require(resources.open() == Result::ok);
    require(table.load(resources, "Misc", error) == Result::ok);
    require(table.lookup("KEY", 1, output) == Result::ok && output == "ARCHIVE");
    reader.text("Localization/Misc.txt", "KEY\tLOOSE\r\n");
    require(table.load(resources, "Misc", error) == Result::ok);
    require(table.lookup("KEY", 1, output) == Result::ok && output == "LOOSE");
}

int main() {
    startup_settings_test();
    initialization_localization_test();
    MemoryReader reader;
    install_fixture(reader);
    ResourceStore resources(reader);
    InitializedGame initialized;
    std::string error;

    require(initialize_test_game(resources, {"Dark Forest", "Animal"}, initialized, error) ==
            Result::ok);
    require(error.empty());
    require(initialized.display.width == 1280 && initialized.display.height == 720);
    require(initialized.display.fullscreen && initialized.display.language == 2);
    require(initialized.startup.screen_width == 1280 && initialized.startup.screen_height == 720 &&
            initialized.startup.fullscreen == 1 && initialized.startup.language == 2);
    require(initialized.options.track == "Dark Forest" && initialized.options.vehicle == "Animal");
    require(initialized.vehicle_config.value("METRICS", "MASS(LBS)") == "3080");
    require(!initialized.garage_localization.empty());

    initialized.options.track = "sentinel";
    require(initialize_test_game(resources, {"../Dark Forest", "Animal"}, initialized, error) ==
            Result::invalid_argument);
    require(initialized.options.track == "sentinel");

    reader.files.erase("Localization/Garage.bin");
    require(initialize_test_game(resources, {"Dark Forest", "Animal"}, initialized, error) ==
            Result::not_found);
    require(error.find("Garage.bin") != std::string::npos);
    require(initialized.options.track == "sentinel");

    install_fixture(reader);
    reader.text("Ini/RoadWars.pse",
                "[ROADWARS]\nSCREENX=-1\nSCREENY=720\nFULLSCREEN=0\nLANGUAGE=0\n", true);
    require(initialize_test_game(resources, {"Dark Forest", "Animal"}, initialized, error) ==
            Result::invalid_argument);
    require(initialized.options.track == "sentinel");

    install_fixture(reader);
    reader.files.erase("Ini/RoadWars.pse");
    require(initialize_test_game(resources, {"Dark Forest", "Animal"}, initialized, error) ==
            Result::ok);
    require(initialized.display.width == 640);
}
