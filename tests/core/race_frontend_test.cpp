#include "tests/core/ui_layout.hpp"
#include "platform/godot/presentation/scene_state.hpp"
#include "platform/godot/presentation/race_frontend.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>

using namespace roadwars;
using HudRenderer = SceneState;
class Files final : public ResourceReader {
  public:
    explicit Files(std::filesystem::path root) : root_(std::move(root)) {}
    Result read(std::string_view name, std::vector<std::byte>& output) override {
        std::ifstream input(root_ / std::filesystem::path(name), std::ios::binary | std::ios::ate);
        if (!input)
            return Result::not_found;
        const auto size = input.tellg();
        if (size < 0)
            return Result::invalid_argument;
        output.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(output.data()), size);
        return input ? Result::ok : Result::invalid_argument;
    }

  private:
    std::filesystem::path root_;
};
int main(int argc, char** argv) {
    struct RecordReader final : ResourceReader {
        std::string config;
        Result read(std::string_view path, std::vector<std::byte>& out) override {
            if (path != "Tracks/Test/User.txt")
                return Result::not_found;
            out.clear();
            for (const auto c : config)
                out.push_back(std::byte(c));
            return Result::ok;
        }
    } record_reader;
    record_reader.config = "[BESTLAP]\nTIME(SECONDS)=30.5\nUSER=Alice\nCHARACTER=Animal\n"
                           "[BESTTIME]\nTIME(SECONDS)=0\nUSER=Ignored\nCHARACTER=Ignored\n";
    ResourceStore record_resources(record_reader);
    RaceTimeRecords records;
    assert(load_race_time_records(record_resources, "Test", records) == Result::ok);
    assert(records.best_lap.seconds == 30.5f && records.best_lap.user == "Alice" &&
           records.best_lap.character == "Animal" && records.best_total.seconds == 0 &&
           records.best_total.user == "NONE");
    record_reader.config = "[BESTLAP]\nTIME(SECONDS)=-1\n[BESTTIME]\nTIME(SECONDS)=0\n";
    assert(load_race_time_records(record_resources, "Test", records) == Result::invalid_argument);
    assert(load_race_time_records(record_resources, "Missing", records) == Result::ok &&
           records.best_lap.seconds == 0);
    // 00489fbb sums all configured slots, including the active unfinished lap.
    FrontendRacer timing;
    timing.lap_times = {31.25f, 30.5f, 2.75f};
    timing.completed_laps = 2;
    RaceLapSummary summary;
    assert(race_lap_summary(timing, 3, summary) == Result::ok);
    assert(summary.best_lap == 30.5f && summary.total == 64.5f);
    timing.lap_times[2] += 1;
    assert(race_lap_summary(timing, 3, summary) == Result::ok && summary.total == 65.5f);
    timing.eliminated = true;
    assert(race_lap_summary(timing, 3, summary) == Result::ok && summary.total_dnf &&
           !summary.best_dnf);
    timing.completed_laps = 0;
    assert(race_lap_summary(timing, 3, summary) == Result::ok && summary.best_dnf);
    timing.finished = true;
    assert(race_lap_summary(timing, 3, summary) == Result::ok && !summary.total_dnf &&
           !summary.best_dnf);
    assert(race_lap_summary(timing, 0, summary) == Result::invalid_argument);
    timing.lap_times[0] = std::numeric_limits<float>::quiet_NaN();
    assert(race_lap_summary(timing, 3, summary) == Result::invalid_argument);
    assert(format_race_time(0) == "NO RECORD");
    assert(format_race_time(0, "EMPTY") == "EMPTY");
    assert(format_race_time(64.5f) == "01'04''50");
    assert(format_race_time(.125f) == "00'00''12");
    assert(format_race_time(.29f) == "00'00''28");
    assert(format_race_time(600.75f) == "10'00''75");
    // Hand-derived fixed outputs from 0048adf5..0048aebc, including __ftol truncation.
    FrontendMapSettings map{{100, 0, 200}, 0.5f, 67, 52, 90};
    assert((map.project({100, 0, 200}) == std::array<int, 2>{67, 404}));
    assert((map.project({120, 0, 240}) == std::array<int, 2>{47, 394}));
    map.rotation_degrees = -90;
    assert((map.project({120, 0, 240}) == std::array<int, 2>{87, 414}));
    map.rotation_degrees = 180;
    assert((map.project({120, 0, 240}) == std::array<int, 2>{77, 384}));
    map.rotation_degrees = 0;
    assert((map.project({120, 0, 240}) == std::array<int, 2>{57, 424}));
    map.start_x = 0;
    assert(map.project({103, 0, 200})[0] == -1);

    // Two rows with a blank row delimiter and double blank columns at row ends.
    Bitmap atlas;
    atlas.width = 8;
    atlas.height = 6;
    atlas.rgba.resize(8 * 6 * 4);
    for (int y : {0, 1, 3, 4})
        for (int x : {0, 1, 3, 4})
            atlas.rgba[(y * 8 + x) * 4] = std::byte{255};
    const std::array<unsigned char, 4> alphabet{'A', 'B', '0', '1'};
    HudBitmapFont font;
    assert(font.decode(atlas, alphabet) == Result::ok);
    assert(font.height() == 2 && font.space_width() == 2);
    assert(font.glyph('B').x == 3 && font.glyph('0').y == 3);
    atlas.rgba.pop_back();
    assert(font.decode(atlas, alphabet) == Result::invalid_argument);
    AmmunitionNotices notices;
    assert(notices.push("MACHINE GUN", 99));
    assert(notices.entries()[0].text == "MACHINE GUN 99" && notices.entries()[0].remaining == 2);
    assert(notices.advance(.5f) == Result::ok);
    assert(notices.push("machine gun", 98));
    assert(notices.entries()[0].text == "MACHINE GUN 98" && notices.entries()[0].remaining == 2);
    assert(notices.push("GATLING GUN", 9));
    assert(notices.push("LAND MINES", 2));
    assert(notices.push("NITROUS BOOST", 0));
    assert(!notices.push("OTHER", 1));
    assert(notices.advance(-1) == Result::invalid_argument);
    assert(notices.advance(std::numeric_limits<float>::infinity()) == Result::invalid_argument);
    assert(notices.entries()[0].remaining == 2);
    assert(notices.advance(3) == Result::ok);
    for (const auto& notice : notices.entries())
        assert(notice.remaining == 0);
    assert(!notices.push("", 1) && !notices.push("MACHINE GUN", -1));
    notices.clear();
    assert(notices.push("MACHINE GUN", 1));
    assert(notices.advance(.5f) == Result::ok);
    assert(notices.push("NITROUS BOOST", 1));
    assert(notices.advance(1.5f) == Result::ok);
    assert(notices.push("NITROUS BOOST", 0));
    // The original loop takes an earlier empty lane before a later matching one.
    assert(notices.entries()[0].text == "NITROUS BOOST 0" &&
           notices.entries()[1].text == "NITROUS BOOST 1");
    notices.clear();
    for (const auto& notice : notices.entries())
        assert(notice.remaining == 0 && notice.text.empty());
    if (argc < 2)
        return 0;

    Files files(argv[1]);
    ResourceStore resources(files);
    assert(resources.open() == Result::ok);
    HudRenderer renderer;
    RaceFrontend hud(renderer);
    std::string error;
    const std::array<std::string, 1> characters{"Animal"};
    const auto result = hud.load(resources, "Dark Forest", {}, characters, error);
    if (result != Result::ok) {
        std::cerr << error << '\n';
        return 1;
    }
    assert(hud.map_settings().rotation_degrees == 90);
    assert(std::abs(hud.map_settings().scale - 0.0459997f) < 1e-8f);
    const auto texture_count = renderer.textures.size();
    std::cerr << "textures=" << texture_count << "\n"; assert(texture_count >= 26); // HUD/cockpit textures and the opaque transition pixel.
    std::array<FrontendRacer, 1> racers{{{{0, 0, 0}, 0}}};
    FrontendFrame frame;
    frame.racers = racers;
    frame.speed = 30;
    frame.rpm = 4000;
    frame.gear_index = 2;
    assert(hud.update(frame) == Result::ok);
    assert(renderer.ui.size() >= 9);
    assert(ui_positions(renderer.ui.front())[0][0] == 512);
    frame.rpm = 1208410.625f;
    frame.speed = 7627.038086f;
    assert(hud.update(frame) == Result::ok);
    frame.speed = std::numeric_limits<float>::max();
    assert(hud.update(frame) == Result::invalid_argument);
    frame.speed = 30;
    frame.rpm = 4000;
    assert(hud.update(frame) == Result::ok);
    const auto& dot = renderer.ui[renderer.ui.size() - 3];
    assert(ui_positions(dot)[0][0] == 63 && ui_positions(dot)[0][1] == 400);
    racers[0].position = {100, 0, 0};
    assert(hud.update(frame) == Result::ok);
    const auto& moved = renderer.ui[renderer.ui.size() - 3];
    assert(ui_positions(moved)[0][1] == 395);
    frame.start_countdown = 9;
    assert(hud.update(frame) == Result::ok && renderer.ui.empty());
    frame.start_countdown = 3.5f;
    assert(hud.update(frame) == Result::ok && renderer.ui.size() == 1);
    const auto digit = renderer.ui.front();
    assert(ui_positions(digit)[2][0] - ui_positions(digit)[0][0] > 20);
    assert(std::abs(ui_colors(digit)[0][3] - 127.f / 255) < 1e-6f);
    assert(ui_positions(digit)[0][0] < 320 && ui_positions(digit)[2][0] > 320);
    frame.start_countdown = .5f;
    assert(hud.update(frame) == Result::ok && renderer.ui.size() > 1);
    frame.start_countdown.reset();
    frame.player_index = 1;
    assert(hud.update(frame) == Result::invalid_argument);
    frame.player_index = 0;
    assert(hud.update(frame) == Result::ok);
    // Native 00489fbb: glass title/column/player panels and half-size record owners.
    racers[0].finished = true;
    frame.time_table_visible = true;
    frame.race_info = FrontendRaceInfo{0, 3, 1, 1};
    frame.time_records = RaceTimeRecords{};
    frame.time_records->best_lap = {30.5f, "COMPUTER", "SARGE"};
    assert(hud.update(frame) == Result::ok);
    std::size_t panels = 0;
    bool half_owner = false;
    for (const auto& q : renderer.ui) {
        if (q.top[3] == .6f && q.rect.y < 200) {
            ++panels;
            assert(q.texture.value == renderer.ui.front().texture.value);
        }
        if (q.rect.x == 320 && q.rect.y > 23 && q.rect.y < 40 && q.rect.height < 12)
            half_owner = true;
    }
    assert(panels == 5 && half_owner);
    racers[0].finished = false;
    frame.time_records.reset();
    frame.race_info.reset();
    frame.time_table_visible = false;
    assert(hud.update(frame) == Result::ok);
    const auto unlocked_frame = renderer.ui;
    frame.weapon_lock_warning = true;
    assert(hud.update(frame) == Result::ok);
    constexpr std::string_view warning = "WEAPONS LOCKED";
    constexpr auto warning_count = warning.size() - 1;
    assert(renderer.ui.size() == unlocked_frame.size() + warning_count);
    assert(renderer.ui.front().layout == UiLayout::top_center);
    const auto& warning_left = renderer.ui.front();
    const auto& warning_right = renderer.ui[warning_count - 1];
    // Native004823f2 anchor300, y5, horizontal-only integer centering.
    assert(std::abs((ui_positions(warning_left)[0][0] + ui_positions(warning_right)[2][0]) / 2 - 300) <=
           .5f);
    for (std::size_t i = 0; i < warning_count; ++i) {
        assert(ui_positions(renderer.ui[i])[0][1] == 5);
        assert((ui_colors(renderer.ui[i])[0] == std::array<float, 4>{1, 0, 0, 102.f / 255}));
        assert((ui_colors(renderer.ui[i])[2] == std::array<float, 4>{1, 1, 0, 102.f / 255}));
    }
    // The current visibility gate suppresses all HUD, including the warning.
    hud.set_visible(false);
    assert(hud.update(frame) == Result::ok && renderer.ui.empty());
    racers[0].finished = true;
    assert(hud.update(frame) == Result::ok && renderer.ui.empty());
    racers[0].finished = false;
    racers[0].eliminated = true;
    assert(hud.update(frame) == Result::ok && renderer.ui.empty());
    racers[0].eliminated = false;
    hud.set_visible(true);
    frame.weapon_lock_warning = false;
    assert(hud.update(frame) == Result::ok && renderer.ui.size() == unlocked_frame.size());
    const std::array<std::string, 3> weapons{"Machine Gun", "Guided Missile", "Land Mines"};
    assert(hud.configure_equipment(resources, "Animal", weapons, error) == Result::ok);
    FrontendEquipmentFrame equipment;
    equipment.selected_item = 1;
    equipment.internal_hp = 25;
    equipment.maximum_internal_hp = 100;
    equipment.armor_hp = {100, 50, 0, -20};
    equipment.maximum_armor_hp = {100, 100, 100, 100};
    equipment.present = {true, true, true};
    equipment.ammunition = {120, 12, 5};
    frame.equipment = equipment;
    assert(hud.update(frame) == Result::ok);
    // Original Animal damage rect14,28..53,101, shiftedX31 and panelY352.
    const auto& internal = renderer.ui[renderer.ui.size() - 5];
    assert(internal.layout == UiLayout::bottom_left);
    assert(ui_positions(internal)[0][0] == 45 && ui_positions(internal)[0][1] == 380);
    assert(ui_positions(internal)[2][0] == 84 && ui_positions(internal)[2][1] == 453);
    assert(ui_colors(internal)[0][0] == 1 && ui_colors(internal)[0][1] == 127.f / 255 &&
           ui_colors(internal)[0][2] == 0);
    const auto& rear = renderer.ui[renderer.ui.size() - 2];
    assert(ui_colors(rear)[0][0] == 1 && ui_colors(rear)[0][1] == 0);
    frame.equipment->selected_item = 3;
    frame.equipment->weapons_unlocked = false;
    assert(hud.update(frame) == Result::ok);
    const auto& icon = renderer.ui[renderer.ui.size() - 4];
    assert(ui_positions(icon)[0][0] == 0 && ui_positions(icon)[0][1] == 352 &&
           ui_colors(icon)[0][0] == 100.f / 255);
    assert(ui_colors(renderer.ui.back())[0][3] == 178.f / 255);
    frame.equipment->weapons_unlocked = true;
    assert(hud.update(frame) == Result::ok && ui_colors(renderer.ui.back())[0][0] == 1);
    frame.equipment->selected_item = 7;
    assert(hud.update(frame) == Result::invalid_argument);
    frame.equipment->selected_item = 3;
    racers[0].eliminated = true;
    assert(hud.update(frame) == Result::ok);
    assert(ui_positions(renderer.ui.front())[0][0] == 0 &&
           ui_positions(renderer.ui.front())[0][1] == 352);
    assert(ui_colors(renderer.ui.back())[0][0] == 229.f / 255 &&
           ui_colors(renderer.ui.back())[0][1] == 0 &&
           ui_colors(renderer.ui.back())[2][1] == 229.f / 255);
    racers[0].eliminated = false;
    racers[0].finished = true;
    assert(hud.update(frame) == Result::ok && renderer.ui.size() == 5);
    racers[0].finished = false;
    frame.equipment.reset();
    const std::array<AmmunitionNotice, 4> messages{
        {{"MACHINE GUN 99", 2}, {"GATLING GUN 9", 2}, {"LAND MINES 2", 2}, {"NITROUS BOOST 0", 2}}};
    frame.ammunition_notices = messages;
    frame.developer_build = false;
    assert(hud.update(frame) == Result::ok);
    const auto without_dev = renderer.ui;
    const auto& last = renderer.ui.back();
    const float message_height = ui_positions(last)[2][1] - ui_positions(last)[0][1];
    assert(ui_positions(last)[0][1] == 440 - 3 * (message_height + 5));
    assert(ui_colors(last)[0][3] == 178.f / 255 && ui_colors(last)[2][3] == 102.f / 255);
    frame.developer_build = true;
    assert(hud.update(frame) == Result::ok && renderer.ui.size() > without_dev.size());
    std::size_t dev_glyphs = 0;
    for (const auto& q : renderer.ui) {
        const bool present =
            std::any_of(without_dev.begin(), without_dev.end(), [&](const auto& p) {
                return ui_positions(q) == ui_positions(p) && ui_uv(q) == ui_uv(p) &&
                       q.texture.value == p.texture.value;
            });
        if (!present) {
            ++dev_glyphs;
            assert(ui_positions(q)[0][1] >= 440 + message_height + 5);
        }
    }
    assert(dev_glyphs > 0);
    for (const auto& message : messages)
        assert(message.remaining == 2);
    const std::array<AmmunitionNotice, 1> fading{{{"MACHINE GUN 0", .25f}}};
    frame.ammunition_notices = fading;
    assert(hud.update(frame) == Result::ok);
    for (const auto& color : ui_colors(renderer.ui.back()))
        assert(color[3] == 127.f / 255);
    frame.ammunition_notices = {};
    frame.developer_build = false;
    hud.set_visible(false);
    assert(hud.update(frame) == Result::ok && renderer.ui.empty());
    hud.start_fade_in();
    assert(hud.update(frame) == Result::ok && renderer.ui.size() == 1);
    assert(ui_positions(renderer.ui.back())[2] == (std::array<float, 2>{640, 480}));
    assert(ui_colors(renderer.ui.back())[0][3] == 1);
    hud.set_visible(true);
    frame.start_countdown = 10;
    assert(hud.update(frame) == Result::ok && renderer.ui.size() == 1);
    assert(ui_colors(renderer.ui.back())[0][3] == 1);
    frame.start_countdown.reset();
    hud.set_visible(false);
    hud.advance_fade(.25f);
    assert(hud.update(frame) == Result::ok && ui_colors(renderer.ui.back())[0][3] == .5f);
    hud.advance_fade(.25f);
    assert(hud.update(frame) == Result::ok && renderer.ui.empty());
    hud.stop();
    assert(renderer.textures.empty());
    assert(hud.load(resources, "Missing Track", {}, characters, error) != Result::ok);
    assert(renderer.textures.empty());
    assert(hud.load(resources, "Dark Forest", {}, characters, error) == Result::ok);
    assert(renderer.textures.size() == texture_count);
    hud.stop();
    assert(renderer.textures.empty());
    std::cout << "ROADWARS_FRONTEND_CORE_OK: original assets, font, map motion and lifecycle\n";
}


