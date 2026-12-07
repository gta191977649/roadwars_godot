#include "tests/core/ui_layout.hpp"
#include "platform/godot/presentation/frontend_canvas.hpp"
#include "platform/godot/presentation/scene_state.hpp"
#include "platform/godot/presentation/frontend_presentation.hpp"
#include "game_src/unresolved/menu_frontend.hpp"
#include "game_src/unresolved/title_attract.hpp"
#include "game_src/unresolved/season_rules.hpp"
#include "game_src/unresolved/frontend_dialog.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>

using namespace roadwars;
namespace {
using TestRenderer = SceneState;
std::vector<std::byte> bmp() {
    constexpr int width = 512, height = 2, stride = 1536;
    std::vector<std::byte> b(54 + stride * height);
    const auto put = [&](int at, unsigned value, int n) {
        for (int i = 0; i < n; ++i)
            b[at + i] = static_cast<std::byte>(value >> (i * 8));
    };
    b[0] = std::byte{'B'};
    b[1] = std::byte{'M'};
    put(2, b.size(), 4);
    put(10, 54, 4);
    put(14, 40, 4);
    put(18, width, 4);
    put(22, height, 4);
    put(26, 1, 2);
    put(28, 24, 2);
    for (int i = 0; i < 200; ++i)
        for (int c = 0; c < 3; ++c)
            b[54 + stride + i * 6 + c] = std::byte{255};
    return b;
}
class MemoryReader final : public ResourceReader {
  public:
    std::map<std::string, std::string> overrides;
    Result read(std::string_view path, std::vector<std::byte>& output) override {
        if (const auto found = overrides.find(std::string(path)); found != overrides.end()) {
            output.clear();
            for (unsigned char c : found->second)
                output.push_back(static_cast<std::byte>(c));
            return Result::ok;
        }
        if (path.ends_with(".pse"))
            return Result::not_found;
        if (path.ends_with(".bmp")) {
            output = bmp();
            return Result::ok;
        }
        std::string text;
        if (path == "Ini/RoadWars.ini")
            text = "[ROADWARS]\nLANGUAGE=0\n";
        else if (path == "Screens/SelectGameOption/Data.ini")
            text = config(
                6, "SELECT GAME", false,
                {"QUICK RACE", "SINGLE RACE", "SEASON RACE", "MULTIPLAYER", "OPTIONS", "EXIT"});
        else if (path == "Screens/Select Option/Data.ini")
            text = config(4, "SELECT OPTION", true, {"GRAPHICS", "SOUND", "GAME", "CONTROLLERS"});
        else if (path == "Screens/Intro/Data.ini")
            text = timed_config(3);
        else if (path == "Screens/Title/Data.ini")
            text = timed_config(7);
        else if (path == "Screens/SelectCharacter/Data.ini")
            text = config(6, "CHARACTER", true,
                          {"Animal", "Alpha", "Big Cat", "Hammer", "Scout", "Shark"});
        else if (path == "Screens/SelectTrack/Data.ini")
            text = config(2, "TRACK", true, {"Dark Forest", "Badlands"});
        else if (path.ends_with("/World/Data.txt"))
            text = "[DATA]\nNUMLAPS=3\n";
        else
            return Result::not_found;
        output.clear();
        for (unsigned char c : text)
            output.push_back(static_cast<std::byte>(c));
        return Result::ok;
    }
    static std::string config(int n, std::string title, bool back,
                              std::vector<std::string> values) {
        auto s = "[INFO]\nNUMSELECTIONS=" + std::to_string(n) +
                 "\nDOFADEIN=1\nTIMESOUT=0\nTIMEOUTSECS=0\nGOBACKENABLED=" + (back ? "1" : "0") +
                 "\nTITLE=" + title + "\nFADESECS=0.3\n";
        for (int i = 0; i < n; ++i)
            s += "[SELECTION" + std::to_string(i) + "]\nVALUE=" + values[i] +
                 "\nISAVAILABLE=1\nDOFADE=1\n";
        return s;
    }
    static std::string timed_config(double duration) {
        return "[INFO]\nNUMSELECTIONS=0\nDOFADEIN=1\nTIMESOUT=1\nTIMEOUTSECS=" +
               std::to_string(duration) + "\nGOBACKENABLED=0\nTITLE=NONE\nFADESECS=0.3\n";
    }
};
class DirectoryReader final : public ResourceReader {
  public:
    std::filesystem::path root;
    explicit DirectoryReader(std::filesystem::path path) : root(std::move(path)) {}
    Result read(std::string_view path, std::vector<std::byte>& out) override {
        std::ifstream file(root / std::filesystem::path(path), std::ios::binary | std::ios::ate);
        if (!file)
            return Result::not_found;
        auto size = file.tellg();
        if (size < 0)
            return Result::invalid_argument;
        out.resize(static_cast<std::size_t>(size));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(out.data()), size);
        return file ? Result::ok : Result::invalid_argument;
    }
};
void advance_checked(MenuFrontend& menu, double elapsed, const FrontendInput& input = {}) {
    std::string error;
    const auto result = menu.advance(elapsed, input, error);
    if (result != Result::ok)
        std::cerr << error << '\n';
    assert(result == Result::ok);
}
void sound_options_tests() {
    struct SoundHost final : SoundOptionsHost {
        SoundOptions saved;
        bool fail{};
        int saves{};
        Result save_sound_options(const SoundOptions& value, std::string& error) override {
            if (fail) {
                error = "SAVE FAILED";
                return Result::unavailable;
            }
            saved = value;
            ++saves;
            return Result::ok;
        }
    } host;
    MemoryReader reader;
    reader.overrides["Ini/RoadWars.ini"] =
        "[ROADWARS]\nLANGUAGE=0\nMUSIC=1\nSFX=.75\nINGAMEMUSIC=.5\n"
        "PLAYMUSICFROMCD=0\nUSE3DSOUNDHARDWARE=1\nSOUNDCHANNELS=20\n";
    ResourceStore resources(reader);
    TestRenderer renderer;
    MenuFrontend menu(resources, make_frontend_presentation(resources, renderer));
    menu.set_sound_options_host(&host);
    std::string error;
    assert(menu.start(error, "sound") == Result::ok);
    const auto press = [&](FrontendInput input) {
        advance_checked(menu, 0, {});
        advance_checked(menu, .06, input);
    };
    FrontendInput down, right, left, back;
    down.down = right.right = left.left = back.back = true;
    assert(menu.option_rows().size() == 6 && !menu.option_rows()[4].available &&
           !menu.option_rows()[5].available);
    press(down);
    press(right); // Native wrap 100 -> 0; music previews immediately.
    assert(menu.music_volume() == 0 && menu.sfx_gain() == .75f);
    advance_checked(menu, 1, right);
    assert(menu.music_volume() == 0); // Held key does not repeat.
    press(left);
    assert(menu.music_volume() == 1);
    press(down);
    press(right);
    assert(std::abs(menu.sfx_gain() - .75f) < 1e-6 && host.saves == 0);
    host.fail = true;
    press(back);
    assert(menu.screen() == "sound" && host.saves == 0 && menu.sfx_gain() == .75f);
    host.fail = false;
    press(back);
    assert(host.saves == 1 && std::abs(host.saved.effects - .8f) < 1e-6);
    assert(host.saved.hardware_3d && host.saved.channels == 20);
    assert(std::abs(menu.sfx_gain() - .8f) < 1e-6);
    SoundOptions loaded;
    assert(load_sound_options(resources, loaded) == Result::ok &&
           std::abs(loaded.effects - host.saved.effects) < 1e-6);
    MenuFrontend reopened(resources, make_frontend_presentation(resources, renderer));
    assert(reopened.start(error, "sound") == Result::ok);
    assert(reopened.option_rows()[2].selected == 16);
    FrontendInput pointer;
    pointer.pointer_accept = true;
    pointer.pointer_x = 615;
    pointer.pointer_y = 240; // Row 3 starts at the vertical center for six equal rows.
    advance_checked(reopened, .06, pointer);
    assert(reopened.selected() == 3 && reopened.option_rows()[3].selected == 11);
    loaded.music = std::numeric_limits<float>::quiet_NaN();
    assert(override_sound_options(resources, loaded) == Result::invalid_argument);
    assert(load_sound_options(resources, loaded) == Result::ok &&
           std::abs(loaded.effects - host.saved.effects) < 1e-6);
    loaded.channels = 9;
    assert(validate_sound_options(loaded) == Result::invalid_argument);
}
void startup_timing_tests() {
    MemoryReader reader;
    ResourceStore resources(reader);
    TestRenderer one_renderer, many_renderer;
    MenuFrontend one(resources, make_frontend_presentation(resources, one_renderer)), many(resources, make_frontend_presentation(resources, many_renderer));
    std::string error;
    assert(one.start(error, "intro") == Result::ok);
    assert(many.start(error, "intro") == Result::ok);
    advance_checked(one, 11.25);
    for (int i = 0; i < 1350; ++i)
        advance_checked(many, 1.0 / 120);
    assert(one.screen() == "loading" && many.screen() == one.screen());
    assert(one.race_requested() && one.race_request().mode == FrontendRaceMode::attract);
    assert(one.race_request().character == many.race_request().character &&
           one.race_request().track == many.race_request().track);
    assert(std::abs(one.screen_time() - .65) < 1e-6);
    assert(std::abs(one.screen_time() - many.screen_time()) < 1e-8);
    // Even a stalled host must present black before the attract loading intro.
    assert(ui_colors(frontend_images(one.commands()).back())[0][3] == 1);
    assert(!one.loading_intro_complete());
    one.release_loading_black();
    advance_checked(one, .3f);
    assert(one.loading_intro_complete());
    // A page boundary with zero remaining time must not lose the pending fade.
    assert(one.start(error, "intro") == Result::ok);
    advance_checked(one, 3);
    assert(one.screen() == "intro");
    advance_checked(one, .3f);
    assert(one.screen() == "title" && one.screen_time() < 1e-8);
    advance_checked(one, 7 + static_cast<double>(.3f));
    assert(one.screen() == "loading" && one.race_requested());
    // Preview freezes automatic routing while continuing the requested page's clock.
    assert(one.preview("intro", 1, "", error) == Result::ok);
    advance_checked(one, 20);
    assert(one.screen() == "intro" && one.screen_time() == 21);
    // Held skip cannot immediately dismiss the next page.
    assert(one.start(error, "intro") == Result::ok);
    FrontendInput skip;
    skip.accept = skip.any_key = true;
    advance_checked(one, .3f, skip);
    assert(one.screen() == "title");
    advance_checked(one, .1, skip);
    assert(one.screen() == "title");
    advance_checked(one, 0);
    advance_checked(one, .3f, skip);
    assert(one.screen() == "main_menu");
    // Attract simulation owns the45-second deadline and the requested exit fade.
    TitleAttract demo;
    demo.start();
    assert(!demo.advance(5));
    assert(demo.advance(1.0 / 60));
    assert(!demo.exiting() && demo.exit_opacity() == 0);
    demo.dismiss();
    assert(!demo.advance(.25) && demo.exit_opacity() == .5f && !demo.black());
    demo.advance(.25);
    assert(demo.black() && demo.exit_opacity() == 1);
    demo.start();
    for (int i = 0; i < 2700; ++i)
        demo.advance(1.0 / 60);
    assert(demo.exiting() && !demo.black());
    demo.advance(.5);
    assert(demo.black());
}
void input_animation_tests() {
    MemoryReader reader;
    ResourceStore resources(reader);
    TestRenderer one_renderer, many_renderer;
    MenuFrontend one(resources, make_frontend_presentation(resources, one_renderer)), many(resources, make_frontend_presentation(resources, many_renderer));
    std::string error;
    assert(one.start(error, "main_menu") == Result::ok);
    assert(many.start(error, "main_menu") == Result::ok);
    FrontendInput right;
    right.right = true;
    advance_checked(one, 0, right);
    advance_checked(many, 0, right);
    advance_checked(one, .0625, right);
    for (int i = 0; i < 8; ++i)
        advance_checked(many, .0625 / 8, right);
    assert(one.selected() == 1 && many.selected() == 1);
    assert(one.selections()[1].radius == 75 && many.selections()[1].radius == 75);
    assert(one.selections()[0].radius == many.selections()[0].radius);
    // A long hold updates animation but cannot repeatedly advance focus.
    advance_checked(one, 5, right);
    assert(one.selected() == 1 && one.selections()[1].radius == 100);
    advance_checked(one, 0);
    advance_checked(one, 0, right);
    assert(one.selected() == 2);
    // Grid boundaries do not wrap across rows.
    advance_checked(one, 0);
    advance_checked(one, 0, right);
    assert(one.selected() == 2);
    FrontendInput down;
    down.down = true;
    advance_checked(one, 0, down);
    assert(one.selected() == 5);
    FrontendInput left;
    left.left = true;
    advance_checked(one, 0, left);
    assert(one.selected() == 4);
    FrontendInput accept;
    accept.accept = true;
    advance_checked(one, .31, accept);
    assert(one.screen() == "select_option");
    advance_checked(one, .31, accept);
    assert(one.screen() == "select_option");
    // Disabled icons remain focusable, but activation reports an unavailable selection.
    auto disabled = MemoryReader::config(2, "SELECT GAME", false, {"OPTIONS", "EXIT"});
    const auto at = disabled.find("ISAVAILABLE=1");
    assert(at != std::string::npos);
    disabled.replace(at, std::string("ISAVAILABLE=1").size(), "ISAVAILABLE=0");
    reader.overrides["Screens/SelectGameOption/Data.ini"] = disabled;
    assert(one.start(error, "main_menu") == Result::ok);
    assert(one.selected() == 1); // Initial focus is the first available icon.
    advance_checked(one, 0, left);
    assert(one.selected() == 0);
    advance_checked(one, 0, accept);
    assert(one.screen() == "main_menu" && one.action() == "selection_unavailable:OPTIONS");
    assert(!one.quit_requested());
}
void malformed_config_tests() {
    const std::string path = "Screens/SelectGameOption/Data.ini";
    const auto valid = MemoryReader::config(2, "SELECT GAME", false, {"OPTIONS", "EXIT"});
    for (const auto& [key, replacement] : std::array<std::pair<std::string, std::string>, 8>{
             {{"NUMSELECTIONS=2", "NUMSELECTIONS=-1"},
              {"NUMSELECTIONS=2", "NUMSELECTIONS=2.5"},
              {"NUMSELECTIONS=2", "NUMSELECTIONS=65"},
              {"FADESECS=0.3", "FADESECS=-0.1"},
              {"FADESECS=0.3", "FADESECS=nan"},
              {"TIMEOUTSECS=0", "TIMEOUTSECS=3601"},
              {"VALUE=OPTIONS", "VALUE="},
              {"ISAVAILABLE=1", "UNRELATED=1"}}}) {
        MemoryReader reader;
        auto malformed = valid;
        const auto at = malformed.find(key);
        assert(at != std::string::npos);
        malformed.replace(at, key.size(), replacement);
        reader.overrides[path] = malformed;
        ResourceStore resources(reader);
        TestRenderer renderer;
        {
            MenuFrontend menu(resources, make_frontend_presentation(resources, renderer));
            std::string error;
            assert(menu.start(error, "main_menu") == Result::invalid_argument);
            assert(!error.empty());
        }
        assert(renderer.textures.empty());
    }
    // A present malformed encoded config must not select a valid plaintext fallback.
    MemoryReader reader;
    auto encoded = valid;
    encoded.replace(encoded.find("NUMSELECTIONS=2"), 15, "NUMSELECTIONS=-1");
    for (char& c : encoded)
        c = static_cast<char>((static_cast<unsigned char>(c) + 1) & 255);
    reader.overrides["Screens/SelectGameOption/Data.pse"] = encoded;
    reader.overrides[path] = valid;
    ResourceStore resources(reader);
    TestRenderer renderer;
    MenuFrontend menu(resources, make_frontend_presentation(resources, renderer));
    std::string error;
    assert(menu.start(error, "main_menu") == Result::invalid_argument);
}
class GraphicsHost final : public GraphicsSettingsHost {
  public:
    GraphicsSettings live{}, saved{};
    int saves{}, restarts{};
    GraphicsCapabilities capabilities() const override {
        return {
            {{"TEST DISPLAY", 1920, 1080}},
            {RenderingBackend::automatic, RenderingBackend::vulkan, RenderingBackend::opengl},
            {AntiAliasing::off, AntiAliasing::fxaa},
            true,
            true,
            true};
    }
    GraphicsSettings current_settings() const override { return live; }
    Result apply_live(const GraphicsSettings& value) override {
        live = value;
        return Result::ok;
    }
    Result persist(const GraphicsSettings& value) override {
        saved = value;
        ++saves;
        return Result::ok;
    }
    RenderingBackend active_backend() const override { return RenderingBackend::vulkan; }
    bool restart_required() const override { return saved.backend == RenderingBackend::opengl; }
    Result restart() override {
        ++restarts;
        return Result::ok;
    }
};
void graphics_menu_tests() {
    MemoryReader reader;
    ResourceStore resources(reader);
    TestRenderer renderer;
    GraphicsHost host;
    MenuFrontend menu(resources, make_frontend_presentation(resources, renderer), &host);
    std::string error;
    assert(menu.start(error, "graphics") == Result::ok);
    assert(menu.option_rows()[0].values[0] == "ORIGINAL (ACTIVE)");
    host.live.width = 1100;
    host.live.height = 700;
    advance_checked(menu, 0);

    const auto press = [&](std::string_view id, bool right = false) {
        const auto rows = menu.option_rows();
        const auto it =
            std::find_if(rows.begin(), rows.end(), [&](const auto& row) { return row.id == id; });
        assert(it != rows.end());
        const int target = static_cast<int>(it - rows.begin());
        while (menu.selected() != target) {
            FrontendInput move;
            move.down = menu.selected() < target;
            move.up = !move.down;
            advance_checked(menu, 0, move);
            advance_checked(menu, 0);
        }
        FrontendInput input;
        input.right = right;
        input.accept = !right;
        advance_checked(menu, 0, input);
        advance_checked(menu, 0);
    };
    GodotFrontendCanvas measure(resources, renderer);
    assert(measure.load(error) == Result::ok);
    const int step = measure.font_height(FrontendFont::body) + 5;
    FrontendInput pointer;
    pointer.pointer_accept = true;
    pointer.pointer_x = 615;
    pointer.pointer_y = 240 - static_cast<int>(menu.option_rows().size()) * step / 2 + step / 2;
    advance_checked(menu, 0, pointer);
    advance_checked(menu, 0);
    assert(menu.option_rows()[0].values[0] == "ENHANCED");
    press("tree_shader", true);
    assert(menu.option_rows()[1].values[0] == "BALANCED");
    assert(host.live.tree_shader); // Draft edits do not reach the live renderer.
    const auto key = [&](FrontendInput input) {
        advance_checked(menu, 0, input);
        advance_checked(menu, 0);
    };
    const auto escape = [&] { key({.back = true}); };
    const auto yes = [&] {
        key({.left = true});
        key({.accept = true});
    };
    const auto reopen = [&] {
        assert(menu.screen() == "main_menu");
        assert(menu.start(error, "graphics") == Result::ok);
    };
    escape();
    assert(menu.screen() == "graphics" && host.live.pipeline == GraphicsPipeline::original);
    escape(); // Cancel the question and keep the draft.
    assert(menu.option_rows()[0].values[0] == "ENHANCED");
    escape();
    key({.accept = true}); // Default NO discards the pipeline-only edit.
    assert(host.saves == 0);
    reopen();
    assert(menu.option_rows()[0].values[0] == "ORIGINAL (ACTIVE)");
    press("page", true);
    press("page", true);
    escape(); // Returning to the saved value leaves without a prompt.
    reopen();
    press("page", true);
    press("preset", true);
    press("tree_shader", true);
    assert(menu.option_rows()[1].values[0] == "CINEMATIC");
    press("shafts", true);
    assert(menu.option_rows()[1].values[0] == "CUSTOM");
    press("fog", true);
    assert(menu.option_rows()[1].values[0] == "CUSTOM");
    press("back");
    yes();
    assert(host.saved.pipeline == GraphicsPipeline::enhanced && host.saved.enhanced.fog == 0 &&
           host.saved.enhanced.shafts == 0 && host.saved.enhanced.glow == 2 && !host.saved.tree_shader);
    reopen();
    assert(menu.option_rows()[0].values[0] == "ENHANCED (ACTIVE)");
    press("page", true);
    escape();
    yes();
    assert(host.saved.pipeline == GraphicsPipeline::original && host.saved.enhanced.shadows == 2);
    reopen();
    host.saves = 0;
    press("display");
    assert(menu.option_rows()[1].values[0] == "1100 X 700");
    press("window_mode", true);
    press("vsync", true);
    press("back");
    escape();
    assert(host.live.vsync && host.saves == 0);
    yes();
    assert(!host.live.vsync && host.saves == 0);
    assert(menu.option_rows().front().id == "confirm");
    advance_checked(menu, 16);
    assert(host.live.vsync && host.saves == 0);
    press("display");
    press("window_mode", true);
    press("vsync", true);
    press("back");
    escape();
    yes();
    press("confirm");
    assert(!host.saved.vsync && host.saves == 1);
    reopen();
    press("chrome_mapping", true);
    assert(host.saved.chrome_mapping);
    escape();
    yes();
    assert(!host.saved.chrome_mapping && host.saves == 2);
    reopen();
    press("display");
    press("backend", true);
    press("backend", true);
    press("back");
    escape();
    yes();
    assert(host.saved.backend == RenderingBackend::opengl);
    reopen();
    press("page", true);
    press("preset", true);
    press("back");
    yes();
    assert(!host.saved.tree_shader); // Presets retain the independent switch.
    reopen();
    press("defaults");
    escape();
    key({.accept = true}); // Discard restoring defaults.
    assert(!host.saved.tree_shader);
    reopen();
    press("defaults");
    escape();
    yes();
    assert(host.saved.tree_shader);
    reopen();
    press("restart");
    assert(host.restarts == 1 && menu.quit_requested());
    MenuFrontend unavailable(resources, make_frontend_presentation(resources, renderer));
    assert(unavailable.start(error, "graphics") == Result::ok);
    assert(unavailable.option_rows().front().id == "unavailable");
    assert(!unavailable.option_rows().front().available);
}
void restart_lifetime_test() {
    MemoryReader reader;
    ResourceStore resources(reader);
    TestRenderer renderer;
    {
        MenuFrontend menu(resources, make_frontend_presentation(resources, renderer));
        std::string error;
        assert(menu.start(error, "main_menu") == Result::ok);
        const auto initial_textures = renderer.textures.size();
        assert(menu.start(error, "main_menu") == Result::ok);
        assert(renderer.textures.size() == initial_textures);
    }
    assert(renderer.textures.empty() && renderer.ui.empty());
}
} // namespace
void season_list_tests() {
    struct Host final : SeasonProfileHost {
        std::vector<std::string> names{"SAVED"};
        int reads{}, erases{};
        bool decode_valid{};
        Result list_seasons(std::vector<std::string>& out, std::string&) override {
            out = names;
            return Result::ok;
        }
        Result read_season(std::string_view, SeasonProfile& profile, std::string& error) override {
            ++reads;
            if (decode_valid) {
                profile = {};
                profile.league = "MISSING LEAGUE";
                profile.total_races = 1;
                profile.racers[0].character = "Animal";
                return Result::ok;
            }
            error = "MALFORMED PROFILE";
            return Result::invalid_argument;
        }
        Result write_season(std::string_view, const SeasonProfile&, std::string&) override {
            return Result::ok;
        }
        Result erase_season(std::string_view name, std::string&) override {
            ++erases;
            std::erase(names, name);
            return Result::ok;
        }
    } host;
    MemoryReader reader;
    reader.overrides["Screens/Select Season Race Type/Data.ini"] =
        MemoryReader::config(2, "SEASON RACE", true, {"NEW SEASON", "LOAD SEASON"});
    for (const auto page : {"Create Season", "Load Season"})
        reader.overrides["Screens/" + std::string(page) + "/Data.ini"] =
            MemoryReader::config(0, page, true, {});
    ResourceStore store(reader);
    TestRenderer renderer;
    MenuFrontend menu(store, make_frontend_presentation(store, renderer));
    menu.set_season_profile_host(&host);
    std::string error;
    assert(menu.start(error, "main_menu") == Result::ok);
    const auto press = [&](FrontendInput input) {
        advance_checked(menu, 0);
        advance_checked(menu, .31, input);
    };
    FrontendInput right, accept, back, up, remove, left;
    right.right = accept.accept = back.back = up.up = remove.delete_key = left.left = true;
    press(right);
    press(right);
    press(accept);
    assert(menu.screen() == "season_type" && menu.assertion_message().empty());
    press(accept);
    assert(menu.screen() == "create_season" && menu.option_rows().size() == 2);
    assert(menu.selected() == 1);
    FrontendInput text;
    text.text = "my/(_)season";
    press(text);
    assert(menu.option_rows()[1].label == "myseason");
    FrontendInput cycle;
    cycle.change_case = true;
    press(cycle);
    assert(menu.option_rows()[1].label == "myseasonA");
    press(remove);
    assert(menu.option_rows()[1].label == "myseason");
    FrontendInput backspace;
    backspace.backspace = true;
    press(backspace);
    assert(menu.option_rows()[1].label == "myseason");
    press(backspace);
    assert(menu.option_rows()[1].label == "myseaso");
    press(accept);
    assert(menu.screen() == "select_character");
    press(back);
    assert(menu.screen() == "create_season");
    press(up);
    press(accept);
    assert(menu.screen() == "create_season"); // Existing rows are delete-only here.
    press(remove);
    assert(menu.screen() == "dialog" && host.erases == 0);
    press(accept); // No is selected by default.
    assert(menu.screen() == "create_season" && host.erases == 0);
    press(up);
    press(remove);
    press(left);
    press(accept);
    assert(menu.screen() == "create_season" && host.erases == 1 && host.names.empty());
    press(back);
    press(right);
    press(accept);
    assert(menu.screen() == "load_season" && menu.option_rows().empty());
    press(accept);
    assert(menu.screen() == "load_season" && host.reads == 0);
    press(back);
    host.names = {"BROKEN"};
    press(right);
    press(accept);
    assert(menu.screen() == "load_season");
    press(accept);
    assert(menu.screen() == "load_season" && host.reads == 1);
    assert(menu.action() == "season_load_error:MALFORMED PROFILE");
    const auto error_quads = renderer.ui.size();
    press(up);
    assert(host.reads == 1 && menu.action() == "season_load_error:MALFORMED PROFILE");
    press(accept); // Dismiss the error; do not retry or leave the list.
    assert(menu.screen() == "load_season" && host.reads == 1 && menu.action().empty());
    assert(renderer.ui.size() < error_quads);
    press(accept); // A deliberate second activation retries the selected profile.
    assert(host.reads == 2 && menu.action() == "season_load_error:MALFORMED PROFILE");
    press(back);
    assert(menu.screen() == "load_season" && menu.action().empty());
    host.decode_valid = true;
    press(accept);
    assert(menu.screen() == "load_season" && host.reads == 3 && !menu.race_requested());
    assert(menu.action().starts_with("season_load_error:"));
}
void assertion_notice_test() {
    MemoryReader reader;
    ResourceStore resources(reader);
    TestRenderer renderer;
    MenuFrontend menu(resources, make_frontend_presentation(resources, renderer));
    std::string error;
    assert(menu.start(error, "main_menu") == Result::ok);
    FrontendInput right, accept;
    right.right = true;
    accept.accept = true;
    const auto press = [&](const FrontendInput& input) {
        advance_checked(menu, 0);
        advance_checked(menu, .31, input);
    };
    press(right);
    press(right);
    press(accept);
    assert(menu.assertion_message() == "SEASON RACE");
    assert(std::any_of(renderer.ui.begin(), renderer.ui.end(), [](const auto& quad) {
        return ui_colors(quad)[0][3] == 1.f;
    }));
    FrontendInput pointer;
    pointer.pointer_accept = true;
    pointer.pointer_x = 320;
    pointer.pointer_y = 315;
    press(pointer); // The previous rectangular assertion button is not a notice button.
    assert(menu.assertion_message() == "SEASON RACE");
    {
        GodotFrontendCanvas measurement(resources, renderer);
        FrontendDialogLayout layout;
        assert(frontend_dialog_layout(measurement, true, layout) == Result::ok);
        pointer.pointer_x = static_cast<float>(layout.button_centers[0][0]);
        pointer.pointer_y = static_cast<float>(layout.button_centers[0][1]);
    }
    press(pointer);
    assert(menu.assertion_message().empty() && menu.screen() == "main_menu");
}
void completed_season_input_test(ResourceReader& reader) {
    struct Host final : SeasonProfileHost {
        SeasonProfile profile;
        int reads{}, writes{};
        Result list_seasons(std::vector<std::string>& names, std::string&) override {
            names = {"COMPLETED"};
            return Result::ok;
        }
        Result read_season(std::string_view, SeasonProfile& output, std::string&) override {
            ++reads;
            output = profile;
            return Result::ok;
        }
        Result write_season(std::string_view, const SeasonProfile&, std::string&) override {
            ++writes;
            return Result::ok;
        }
        Result erase_season(std::string_view, std::string&) override {
            assert(false);
            return Result::unavailable;
        }
    } host;
    ResourceStore resources(reader);
    assert(resources.open() == Result::ok);
    std::string error;
    std::uint32_t seed = 1;
    assert(initialize_season(resources, host.profile, "ANIMAL", "AMATEUR", seed, error) ==
           Result::ok);
    host.profile.completed_races = host.profile.total_races;
    TestRenderer renderer;
    MenuFrontend menu(resources, make_frontend_presentation(resources, renderer));
    menu.set_season_profile_host(&host);
    assert(menu.start(error, "main_menu") == Result::ok);
    FrontendInput right, accept;
    right.right = true;
    accept.accept = accept.any_key = true; // Native keyboard events set both fields.
    const auto press = [&](const FrontendInput& input) {
        advance_checked(menu, 0);
        advance_checked(menu, .31, input);
    };
    press(right);
    press(right);
    press(accept);
    press(right);
    press(accept);
    assert(menu.screen() == "load_season");
    advance_checked(menu, 0);
    advance_checked(menu, 1.0 / 60, accept);
    for (int frame = 0; frame < 60; ++frame)
        advance_checked(menu, 1.0 / 60, accept);
    advance_checked(menu, 1.0 / 60);
    assert(menu.screen() == "select_league" && host.reads == 1 && host.writes == 0);
    assert(menu.race_request().season_profile->completed_races == host.profile.total_races);
    press(accept); // A separate press may deliberately enter the next league.
    assert(menu.screen() == "start_race_summary" && host.writes == 1);
    assert(menu.race_request().season_profile->completed_races == 0);
}
int main(int argc, char** argv) {
    assertion_notice_test();
    season_list_tests();
    sound_options_tests();
    startup_timing_tests();
    input_animation_tests();
    malformed_config_tests();
    restart_lifetime_test();
    graphics_menu_tests();
    assert((MenuFrontend::icon_center(6, 5) == std::array<int, 2>{530, 348}));
    assert((MenuFrontend::icon_center(4, 2) == std::array<int, 2>{160, 340}));
    MemoryReader reader;
    ResourceStore resources(reader);
    TestRenderer renderer;
    {
        MenuFrontend menu(resources, make_frontend_presentation(resources, renderer));
        std::string error;
        assert(menu.start(error, "main_menu") == Result::ok);
        assert(menu.selections().size() == 6 && menu.selected() == 0);
        FrontendInput right;
        right.right = true;
        assert(menu.advance(.0625, right, error) == Result::ok);
        assert(menu.selected() == 1 && menu.selections()[1].radius == 75);
        assert(menu.advance(.0625, right, error) == Result::ok);
        assert(menu.selected() == 1 && menu.selections()[1].radius == 100);
        menu.advance(0, {}, error);
        FrontendInput down;
        down.down = true;
        menu.advance(0, down, error);
        assert(menu.selected() == 4);
        menu.advance(0, {}, error);
        FrontendInput accept;
        accept.accept = true;
        assert(menu.advance(.31, accept, error) == Result::ok && menu.screen() == "select_option");
        menu.advance(0, {}, error);
        FrontendInput back;
        back.back = true;
        assert(menu.advance(.31, back, error) == Result::ok && menu.screen() == "main_menu");
        assert(menu.advance(std::numeric_limits<double>::quiet_NaN(), {}, error) ==
               Result::invalid_argument);
        assert(menu.preview("unknown", 0, "", error) == Result::not_found);
        assert(menu.preview("main_menu", 1, "", error) == Result::ok);
    }
    assert(renderer.textures.empty() && renderer.ui.empty());
    if (argc > 1) {
        DirectoryReader original(argv[1]);
        completed_season_input_test(original);
        ResourceStore store(original);
        assert(store.open() == Result::ok);
        MenuFrontend menu(store, make_frontend_presentation(store, renderer));
        std::string error;
        if (menu.start(error) != Result::ok) {
            std::cerr << error << '\n';
            return 1;
        }
        assert(menu.advance(31, {}, error) == Result::ok);
        assert(menu.screen() == "loading" && menu.race_requested() &&
               menu.race_request().mode == FrontendRaceMode::attract);
        {
            TestRenderer split_renderer;
            MenuFrontend split(store, make_frontend_presentation(store, split_renderer));
            assert(split.start(error) == Result::ok);
            for (int frame = 0; frame < 1860; ++frame)
                advance_checked(split, 1.0 / 60);
            assert(split.screen() == menu.screen());
            assert(std::abs(split.screen_time() - menu.screen_time()) < 1e-6);
        }
        for (const auto& info : MenuFrontend::screens()) {
            if (info.custom)
                continue;
            if (menu.preview(info.id, 1, "", error) != Result::ok) {
                std::cerr << info.id << ": " << error << '\n';
                return 1;
            }
        }
        const auto press = [&](bool accept, bool right, bool down, bool back) {
            assert(menu.advance(0, {}, error) == Result::ok);
            FrontendInput input;
            input.accept = accept;
            input.right = right;
            input.down = down;
            input.back = back;
            assert(menu.advance(.31, input, error) == Result::ok);
        };
        assert(menu.start(error, "main_menu") == Result::ok);
        press(false, true, false, false);
        press(false, true, false, false); // SEASON RACE
        press(true, false, false, false);
        assert(menu.screen() == "main_menu" && menu.assertion_message() == "SEASON RACE");
        const auto frozen_time = menu.screen_time();
        press(false, true, false, false);
        assert(menu.selected() == 2 && menu.screen_time() == frozen_time);
        press(false, false, false, true);
        assert(menu.assertion_message().empty() && menu.screen() == "main_menu");
        // Multiplayer uses the same modal, including pointer dismissal.
        press(false, false, false, false);
        FrontendInput left;
        left.left = true;
        menu.advance(.31, left, error);
        menu.advance(0, {}, error);
        menu.advance(.31, left, error);
        menu.advance(0, {}, error);
        press(false, false, true, false);
        press(true, false, false, false);
        assert(menu.assertion_message() == "MULTIPLAYER");
        menu.advance(0, {}, error);
        FrontendInput close;
        close.pointer_accept = true;
        {
            GodotFrontendCanvas measurement(store, renderer);
            FrontendDialogLayout layout;
            assert(frontend_dialog_layout(measurement, true, layout) == Result::ok);
            close.pointer_x = static_cast<float>(layout.button_centers[0][0]);
            close.pointer_y = static_cast<float>(layout.button_centers[0][1]);
        }
        assert(menu.advance(0, close, error) == Result::ok && menu.assertion_message().empty());
        assert(menu.start(error, "main_menu") == Result::ok);
        assert(menu.menu_music_requested());
        press(false, true, false, false); // SINGLE RACE
        press(true, false, false, false);
        assert(menu.screen() == "select_character");
        press(true, false, false, false);
        assert(menu.screen() == "select_track");
        press(false, false, true, false); // Dark Forest
        press(true, false, false, false);
        assert(menu.screen() == "start_race_summary" && !menu.race_requested());
        assert(menu.race_request().mode == FrontendRaceMode::single);
        assert(menu.race_request().player_loadout &&
               menu.race_request().player_loadout->weapons[0].empty());
        assert(menu.race_request().laps == 2);
        press(true, false, false, false); // Garage loading.
        for (int frame = 0; menu.screen() == "loading" && frame < 30; ++frame)
            advance_checked(menu, .1);
        assert(menu.screen() == "modify_vehicle" && menu.garage_session());
        assert(menu.garage_session()->state().cash == 25000);
        press(false, false, true, false);
        press(false, false, true, false);
        press(true, false, false, false); // Weapons.
        assert(menu.option_rows().size() == 3);
        press(false, false, true, false);
        press(false, false, true, false);
        press(true, false, false, false);
        for (int confirmation = 0; menu.garage_confirmation_pending() && confirmation < 3;
             ++confirmation) {
            advance_checked(menu, 0);
            FrontendInput yes;
            yes.left = true;
            advance_checked(menu, 0, yes);
            press(true, false, false, false);
        }
        assert(menu.garage_session()->state().cash == 15000 &&
               ResourceStore::canonical(menu.garage_session()->state().loadout.weapons[0]) ==
                   "MACHINE GUN");
        assert(menu.race_request().player_loadout &&
               ResourceStore::canonical(menu.race_request().player_loadout->weapons[0]) ==
                   "MACHINE GUN");
        press(true, false, false, false); // Offer sell-back.
        assert(menu.garage_confirmation_pending());
        press(false, false, false, true); // Native confirmation ignores Escape.
        assert(menu.garage_confirmation_pending());
        press(true, false, false, false); // Default No declines.
        assert(!menu.garage_confirmation_pending() && menu.garage_session()->state().cash == 15000);
        // Rejection uses native 004b090a: Escape/outside clicks do not dismiss it.
        press(false, false, false, false);
        FrontendInput choose_quality;
        choose_quality.up = true;
        advance_checked(menu, 0, choose_quality);
        for (int i = 0; i < 7; ++i) {
            advance_checked(menu, 0);
            FrontendInput next;
            next.right = true;
            advance_checked(menu, 0, next);
        }
        press(false, false, true, false);
        press(true, false, false, false);
        assert(menu.garage_notice_pending() && !menu.garage_confirmation_pending());
        assert(menu.garage_session()->state().cash == 15000);
        const auto notice_time = menu.screen_time();
        const auto notice_layer = menu.commands();
        const std::vector<UiImage> notice_commands(frontend_images(notice_layer).begin(), frontend_images(notice_layer).end());
        press(false, false, false, true);
        assert(menu.garage_notice_pending());
        advance_checked(menu, 0);
        FrontendInput outside;
        outside.pointer_accept = true;
        outside.pointer_x = outside.pointer_y = 0;
        advance_checked(menu, 1, outside);
        assert(menu.garage_notice_pending() && menu.screen_time() == notice_time);
        assert(frontend_images(menu.commands()).size() == notice_commands.size());
        for (std::size_t i = 0; i < notice_commands.size(); ++i) {
            assert(ui_positions(frontend_images(menu.commands())[i]) == ui_positions(notice_commands[i]));
            assert(ui_colors(frontend_images(menu.commands())[i]) == ui_colors(notice_commands[i]));
        }
        press(true, false, false, false);
        assert(!menu.garage_notice_pending() && menu.garage_session()->state().cash == 15000);
        advance_checked(menu, 0);
        advance_checked(menu, 0, choose_quality);
        for (int i = 0; i < 7; ++i) {
            advance_checked(menu, 0);
            FrontendInput previous;
            previous.left = true;
            advance_checked(menu, 0, previous);
        }
        press(false, false, true, false);
        // Native store input remains live while doors close. Inputs below consume no
        // presentation time, so every assertion precedes the threshold swap.
        const auto rapid = [&](FrontendInput input) {
            advance_checked(menu, 0);
            advance_checked(menu, 0, input);
        };
        FrontendInput up, down_store, right_store, left_store, accept_store, back_store;
        up.up = true;
        down_store.down = true;
        right_store.right = true;
        left_store.left = true;
        accept_store.accept = true;
        back_store.back = true;
        rapid(up);
        rapid(up); // Item row.
        const auto old_item = menu.garage_selection();
        rapid(right_store);
        rapid(right_store); // Repeated right does not queue two item increments.
        rapid(left_store);  // Latest direction wins, relative to the still-current Front.
        assert(menu.garage_selection().item == old_item.item);
        rapid(down_store);
        rapid(right_store); // Quality changes the old Front while doors keep closing.
        assert(menu.garage_selection().item == old_item.item &&
               menu.garage_selection().product != old_item.product);
        rapid(left_store);
        assert(menu.garage_selection().product == old_item.product);
        rapid(down_store);
        rapid(accept_store); // Action on current Front still offers Machine Gun sell-back.
        assert(menu.garage_confirmation_pending());
        const auto modal_time = menu.screen_time();
        advance_checked(menu, 1);
        assert(menu.screen_time() == modal_time && menu.garage_selection().item == old_item.item);
        rapid(accept_store); // Default No declines; resume the same closing doors.
        advance_checked(menu, 1);
        assert(menu.garage_selection().item == 2 && menu.garage_session()->state().cash == 15000);
        rapid(up);
        rapid(up);
        rapid(right_store); // Start Rear -> Front, then abandon it before the threshold.
        rapid(back_store);
        assert(menu.screen() == "modify_vehicle");
        rapid(down_store);
        rapid(down_store);
        rapid(accept_store); // Reenter Weapons with the installed Front selected.
        assert(menu.garage_selection().item == 0 &&
               menu.garage_selection().product == old_item.product);
        advance_checked(menu, 1);
        assert(menu.garage_selection().item == 0); // Abandoned transition cannot arrive later.
        press(false, false, false, true);          // Garage.
        press(false, false, false, true);          // Summary.
        assert(menu.screen() == "start_race_summary");
        press(false, false, false, true);
        assert(menu.screen() == "select_track");
        press(true, false, false, false);
        press(false, true, false, false);
        press(true, false, false, false);
        assert(menu.screen() == "loading" && menu.race_requested() && !menu.menu_music_requested());
        assert(menu.music_path() ==
               "Characters/" + std::string(menu.selected_character()) + "/ThemeMusic.wav");
        assert(menu.selected_character() == menu.race_request().character);
        press(false, false, false, true);
        assert(menu.screen() == "loading" && menu.race_requested());
        assert(menu.start(error, "main_menu") == Result::ok);
        press(true, false, false, false); // QUICK RACE
        press(true, false, false, false);
        press(false, false, true, false);
        press(true, false, false, false);
        assert(menu.screen() == "loading" && menu.race_requested());
        assert(menu.race_request().mode == FrontendRaceMode::quick &&
               !menu.race_request().player_loadout);
        assert(menu.show_pause({}, error) == Result::ok && menu.screen() == "pause");
        FrontendInput accept;
        accept.accept = true;
        assert(menu.advance(0, accept, error) == Result::ok &&
               menu.action() == "race_pause:CONTINUE");
        menu.advance(0, {}, error);
        FrontendInput down;
        down.down = true;
        menu.advance(0, down, error);
        menu.advance(0, {}, error);
        assert(menu.advance(0, accept, error) == Result::ok &&
               menu.action() == "race_pause:RESTART RACE");
        menu.advance(0, {}, error);
        menu.advance(0, down, error);
        menu.advance(0, {}, error);
        assert(menu.advance(0, accept, error) == Result::ok &&
               menu.action() == "race_pause:REPLAY");
        assert(menu.show_pause({}, error, false, false) == Result::ok);
        for (const auto& row : menu.option_rows())
            assert(row.label != "REPLAY");
        assert(menu.show_pause({}, error, true, false) == Result::ok);
        FrontendInput cancel_terminal;
        cancel_terminal.back = true;
        assert(menu.advance(0, cancel_terminal, error) == Result::ok &&
               menu.action() == "race_pause:CANCEL");
        std::cout << "Original-asset frontend startup and generic screen coverage passed\n";
    }
    std::cout << "Frontend navigation, timing and lifetime tests passed\n";
}
