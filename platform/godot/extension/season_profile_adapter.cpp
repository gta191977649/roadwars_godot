#include "platform/godot/extension/season_profile_adapter.hpp"
#include "platform/godot/extension/game_files.hpp"
#include "game_src/unresolved/resource_store.hpp"
#include "game_src/unresolved/weapon_runtime.hpp"
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <algorithm>
#include <map>
#include <sstream>

namespace roadwars {
namespace {
constexpr const char* kUnlockDirectory = "user://Saved Seasons";
bool ensure_directory(const godot::String& directory, std::string& error) {
    const auto result = godot::DirAccess::make_dir_recursive_absolute(directory);
    if (result == godot::OK || result == godot::ERR_ALREADY_EXISTS)
        return true;
    error = "Cannot create persistence directory";
    return false;
}
std::vector<std::string> unlock_paths() {
    std::vector<std::string> paths{"Screens/SelectCharacter/Data.ini",
                                    "Screens/SelectTrack/Data.ini"};
    for (const auto& weapon : weapon_descriptors())
        paths.push_back("Cars/Shared/Weapons/" + std::string(weapon_slot_name(weapon.slot)) + "/" +
                        std::string(weapon.name) + "/Data.ini");
    return paths;
}
bool availability_key(std::string_view path, std::string_view key) {
    if (ResourceStore::canonical(path).starts_with("CARS/"))
        return key == "PRICE/ISAVAILABLE";
    if (!key.starts_with("SELECTION") || !key.ends_with("/ISAVAILABLE"))
        return false;
    const auto digits = key.substr(9, key.size() - 9 - 12);
    return !digits.empty() && digits.size() <= 3 &&
           std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; });
}
} // namespace
Result SeasonProfileAdapter::persist_unlocks(ResourceStore& resources, std::string& error) {
    std::string text = "RoadWars unlock overrides v1\n";
    for (const auto& path : unlock_paths())
        for (const auto& [key, value] : resources.configuration_overrides(path))
            if (availability_key(path, key) && value == "1")
                text += ResourceStore::canonical(path) + '\t' + key + "\n";
    if (!ensure_directory(kUnlockDirectory, error))
        return Result::unavailable;
    const auto path = godot::String(kUnlockDirectory).path_join("unlocks.dat");
    auto file = godot::FileAccess::open(path + godot::String(".tmp"), godot::FileAccess::WRITE);
    if (file.is_null()) {
        error = "Cannot open season unlock data";
        return Result::unavailable;
    }
    file->store_string(godot::String::utf8(text.c_str()));
    file->flush();
    const auto status = file->get_error();
    file->close();
    if (status != godot::OK ||
        godot::DirAccess::rename_absolute(path + godot::String(".tmp"), path) != godot::OK) {
        error = "Cannot commit season unlock data";
        return Result::unavailable;
    }
    error.clear();
    return Result::ok;
}
Result SeasonProfileAdapter::load_unlocks(ResourceStore& resources, std::string& error) {
    const auto path = godot::String(kUnlockDirectory).path_join("unlocks.dat");
    if (!godot::FileAccess::file_exists(path))
        return Result::ok;
    const auto file = godot::FileAccess::open(path, godot::FileAccess::READ);
    if (file.is_null() || file->get_length() > 65536) {
        error = "Invalid season unlock data";
        return Result::invalid_argument;
    }
    const auto native = file->get_as_text();
    std::istringstream stream(native.utf8().get_data());
    std::string line;
    if (!std::getline(stream, line) || line != "RoadWars unlock overrides v1") {
        error = "Invalid season unlock data header";
        return Result::invalid_argument;
    }
    std::map<std::string, std::string> paths;
    for (const auto& candidate : unlock_paths())
        paths[ResourceStore::canonical(candidate)] = candidate;
    std::vector<std::pair<std::string, std::string>> entries;
    while (std::getline(stream, line)) {
        const auto tab = line.find('\t');
        if (tab == std::string::npos || line.find('\t', tab + 1) != std::string::npos) {
            error = "Invalid season unlock data row";
            return Result::invalid_argument;
        }
        const auto found = paths.find(line.substr(0, tab));
        const auto key = line.substr(tab + 1);
        if (found == paths.end() || !availability_key(found->second, key)) {
            error = "Unknown season unlock data field";
            return Result::invalid_argument;
        }
        const auto slash = key.find('/');
        Configuration config;
        if (config.load(resources, found->second) != Result::ok ||
            config.value(key.substr(0, slash), "ISAVAILABLE").empty()) {
            error = "Season unlock configuration unavailable";
            return Result::unavailable;
        }
        entries.emplace_back(found->second, key.substr(0, slash));
    }
    for (const auto& [entry_path, section] : entries)
        if (resources.set_configuration_override(entry_path, section, "ISAVAILABLE", "1") !=
            Result::ok) {
            error = "Cannot apply season unlock data";
            return Result::invalid_argument;
        }
    error.clear();
    return Result::ok;
}
// Original directory and suffix: 00616610/00616634 and 00616608/0061662c.
// Resolve against the selected installation, independently of the host process CWD.
godot::String SeasonProfileAdapter::save_directory(std::string& error) const {
    godot::String issue;
    auto path = resolve_game_path(game_root_, "Saved Seasons", true, issue);
    if (path.is_empty()) {
        if (!issue.begins_with("Missing resource:")) {
            error = issue.utf8().get_data();
            return {};
        }
        path = game_root_.path_join("Saved Seasons");
    }
    error.clear();
    return path;
}
godot::String SeasonProfileAdapter::save_path(std::string_view name, std::string& error) const {
    const auto directory = save_directory(error);
    if (directory.is_empty())
        return {};
    const auto filename = godot::String::utf8(std::string(name).c_str()) + ".pse";
    if (!godot::DirAccess::dir_exists_absolute(directory))
        return directory.path_join(filename);
    godot::String issue;
    auto path = resolve_game_path(directory, filename, false, issue);
    if (path.is_empty()) {
        if (!issue.begins_with("Missing resource:")) {
            error = issue.utf8().get_data();
            return {};
        }
        path = directory.path_join(filename);
    }
    return path;
}
Result SeasonProfileAdapter::list_seasons(std::vector<std::string>& output, std::string& error) {
    const auto directory = save_directory(error);
    if (directory.is_empty())
        return Result::unavailable;
    std::map<std::string, std::string> names;
    if (godot::DirAccess::dir_exists_absolute(directory)) {
        const auto files = godot::DirAccess::get_files_at(directory);
        for (int64_t i = 0; i < files.size(); ++i) {
            if (files[i].get_extension().to_lower() != "pse")
                continue;
            const std::string name = files[i].get_basename().utf8().get_data();
            if (valid_season_profile_name(name))
                names[ResourceStore::canonical(name)] = name;
        }
    }
    output.clear();
    for (const auto& [key, name] : names)
        output.push_back(name);
    return Result::ok;
}
Result SeasonProfileAdapter::read_season(std::string_view name, SeasonProfile& output,
                                         std::string& error) {
    if (!valid_season_profile_name(name)) {
        error = "Invalid season profile name";
        return Result::invalid_argument;
    }
    const auto path = save_path(name, error);
    if (path.is_empty())
        return Result::unavailable;
    const auto file = godot::FileAccess::open(path, godot::FileAccess::READ);
    if (file.is_null()) {
        error = "Cannot open season profile";
        return Result::not_found;
    }
    if (file->get_length() != kSeasonProfileSize) {
        error = "Invalid season profile byte length";
        return Result::invalid_argument;
    }
    const auto bytes = file->get_buffer(kSeasonProfileSize);
    return decode_season_profile(
        {reinterpret_cast<const std::byte*>(bytes.ptr()), static_cast<std::size_t>(bytes.size())},
        output, error);
}
Result SeasonProfileAdapter::write_season(std::string_view name, const SeasonProfile& profile,
                                          std::string& error) {
    if (!valid_season_profile_name(name)) {
        error = "Invalid season profile name";
        return Result::invalid_argument;
    }
    std::vector<std::byte> bytes;
    const auto result = encode_season_profile(profile, bytes, error);
    if (result != Result::ok)
        return result;
    const auto path = save_path(name, error);
    if (path.is_empty() || !ensure_directory(path.get_base_dir(), error))
        return Result::unavailable;
    const auto temporary = path + godot::String(".tmp");
    auto file = godot::FileAccess::open(temporary, godot::FileAccess::WRITE);
    if (file.is_null()) {
        error = "Cannot open temporary season profile";
        return Result::unavailable;
    }
    godot::PackedByteArray packed;
    packed.resize(static_cast<int64_t>(bytes.size()));
    std::copy(bytes.begin(), bytes.end(), reinterpret_cast<std::byte*>(packed.ptrw()));
    const bool written = file->store_buffer(packed);
    file->flush();
    const auto file_error = file->get_error();
    file->close();
    if (!written || file_error != godot::OK ||
        godot::DirAccess::rename_absolute(temporary, path) != godot::OK) {
        error = "Cannot commit season profile";
        return Result::unavailable;
    }
    return Result::ok;
}
Result SeasonProfileAdapter::erase_season(std::string_view name, std::string& error) {
    if (!valid_season_profile_name(name)) {
        error = "Invalid season profile name";
        return Result::invalid_argument;
    }
    const auto path = save_path(name, error);
    if (path.is_empty())
        return Result::unavailable;
    if (godot::FileAccess::file_exists(path) &&
        godot::DirAccess::remove_absolute(path) != godot::OK) {
        error = "Cannot remove season profile";
        return Result::unavailable;
    }
    error.clear();
    return Result::ok;
}
} // namespace roadwars
