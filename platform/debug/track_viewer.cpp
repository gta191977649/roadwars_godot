#include "platform/debug/track_viewer.hpp"
#include "game_src/unresolved/contact_orientation.hpp"
#include "game_src/unresolved/garage_session.hpp"
#include "game_src/unresolved/race_route.hpp"
#include "platform/godot/extension/debug_overlay.hpp"
#include "platform/godot/extension/graphics_settings_adapter.hpp"
#include "platform/godot/rendering/godot_scene_presentation.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/input.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <imgui.h>
#include <limits>
#include <stdexcept>

namespace roadwars {
namespace {
constexpr float kRadians = 0.017453292519943295f;
godot::String text(std::string_view v) { return godot::String::utf8(v.data(), v.size()); }
godot::Vector3 vector(Vec3 p) { return {p.x, p.y, p.z}; }
Vec3 point(godot::Vector3 p) { return {p.x, p.y, p.z}; }
godot::Vector3 reflected(godot::Vector3 p) { return {p.x, p.y, -p.z}; }
godot::Array array(Vec3 p) {
    godot::Array a;
    a.push_back(p.x);
    a.push_back(p.y);
    a.push_back(p.z);
    return a;
}
float number(godot::Variant v, double low, double high) {
    if (v.get_type() != godot::Variant::FLOAT && v.get_type() != godot::Variant::INT)
        throw std::runtime_error("Expected a numeric layout value");
    const double n = v;
    if (!std::isfinite(n) || n < low || n > high)
        throw std::runtime_error("Layout value is outside its supported range");
    return static_cast<float>(n);
}
std::uint64_t integer(godot::Variant v, double low, double high) {
    number(v, low, high);
    const double n = v;
    if (std::floor(n) != n)
        throw std::runtime_error("Expected an integer layout value");
    return static_cast<std::uint64_t>(n);
}
Vec3 read_vector(godot::Variant v) {
    if (v.get_type() != godot::Variant::ARRAY)
        throw std::runtime_error("Expected a three component vector");
    const godot::Array a = v;
    if (a.size() != 3)
        throw std::runtime_error("Expected a three component vector");
    return {number(a[0], -1e7, 1e7), number(a[1], -1e7, 1e7), number(a[2], -1e7, 1e7)};
}
std::string string(godot::Variant v) {
    if (v.get_type() != godot::Variant::STRING)
        throw std::runtime_error("Expected a layout string");
    return godot::String(v).utf8().get_data();
}
bool boolean(godot::Variant v) {
    if (v.get_type() != godot::Variant::BOOL)
        throw std::runtime_error("Expected a layout boolean");
    return v;
}
bool same(const godot::Dictionary& a, const godot::Dictionary& b) {
    return godot::JSON::stringify(a) == godot::JSON::stringify(b);
}
bool contains(const std::vector<std::string>& values, std::string_view value) {
    return std::any_of(values.begin(), values.end(), [&](const auto& item) {
        return ResourceStore::canonical(item) == ResourceStore::canonical(value);
    });
}
godot::Transform3D pose(const Transform& t) {
    return {godot::Basis(vector(t.basis[0]), vector(t.basis[1]), vector(t.basis[2])),
            vector(t.origin)};
}
bool ray_triangle(godot::Vector3 origin, godot::Vector3 direction, godot::Vector3 a,
                  godot::Vector3 b, godot::Vector3 c, float& distance) {
    const auto edge = b - a, second = c - a, cross = direction.cross(second);
    const auto determinant = edge.dot(cross);
    if (std::abs(determinant) < 1e-7f)
        return false;
    const auto relative = origin - a;
    const auto u = relative.dot(cross) / determinant;
    const auto q = relative.cross(edge);
    const auto v = direction.dot(q) / determinant;
    const auto t = second.dot(q) / determinant;
    if (u < 0 || v < 0 || u + v > 1 || t <= 0 || t >= distance)
        return false;
    distance = t;
    return true;
}
} // namespace

TrackViewerController::TrackViewerController(
    godot::Node& host, ResourceStore& resources, GodotScenePresentation& renderer,
    GraphicsSettingsAdapter& graphics, DebugOverlayAdapter& overlay, std::string track,
    std::string car, std::optional<ClassicGraphics> race_profile, float race_fov)
    : host_(host), resources_(resources), renderer_(renderer), graphics_(graphics),
      overlay_(overlay) {
    entry_classic_ = renderer_.classic_controls();
    entry_graphics_ = graphics_.current_settings();
    entry_exclusive_ = overlay_.ui().exclusive_windows;
    entry_console_ = overlay_.ui().show_console;
    discover_assets();
    document_.track = contains(tracks_, track)           ? track
                      : contains(tracks_, "Dark Forest") ? "Dark Forest"
                                                         : tracks_.front();
    load_world();
    document_.fov = race_fov;
    if (race_profile) {
        renderer_.classic_controls() = *race_profile;
        renderer_.classic_controls().track = document_.track;
        renderer_.classic_controls().save = renderer_.classic_controls().reload = false;
        if (!switch_pipeline(race_profile->enhanced && race_profile->view != 1)) {
            graphics_.apply_live(entry_graphics_);
            throw std::runtime_error(status_);
        }
    }
    baseline_profile_ = renderer_.classic_controls();
    baseline_quality_ = graphics_.current_settings();
    add_vehicle(contains(cars_, car) ? car : cars_.front());
    focus_selected();
    std::strcpy(layout_name_.data(), "Untitled");
    overlay_.ui().exclusive_windows = true;
    overlay_.ui().show_console = false;
    overlay_.extra_windows = [this] { draw_ui(); };
    overlay_.focus(true);
    undo_.clear();
    saved_ = serialize();
    status_ = "Ready. Hold RMB to fly; drag a vehicle to move it.";
    godot::RenderingServer::get_singleton()->global_shader_parameter_set("trackview_clock", true);
    godot::Input::get_singleton()->set_mouse_mode(godot::Input::MOUSE_MODE_VISIBLE);
}
TrackViewerController::~TrackViewerController() {
    focus_lost();
    overlay_.extra_windows = {};
    overlay_.ui().exclusive_windows = entry_exclusive_;
    overlay_.ui().show_console = entry_console_;
    overlay_.ui().hidden = false;
    overlay_.ui().world_input_rect.reset();
    godot::RenderingServer::get_singleton()->global_shader_parameter_set("trackview_clock", false);
    visuals_.clear();
    world_.reset();
    graphics_.apply_live(entry_graphics_);
    renderer_.classic_controls() = entry_classic_;
    renderer_.classic_controls().changed = true;
    renderer_.sync_classic_controls();
}
void TrackViewerController::discover_assets() {
    Configuration config;
    float count{};
    if (config.load(resources_, "Screens/SelectTrack/Data.ini") != Result::ok ||
        config.number("INFO", "NUMSELECTIONS", count) != Result::ok || count < 1 || count > 256)
        throw std::runtime_error("Trackviewer cannot load the original track catalog");
    for (int i = 0; i < int(count); ++i) {
        const auto section = "SELECTION" + std::to_string(i);
        float available{};
        const auto name = config.value(section, "VALUE");
        if (config.number(section, "ISAVAILABLE", available) == Result::ok && available &&
            !name.empty())
            tracks_.push_back(name);
    }
    // Catalog entries cover archived and loose resources without installation path guesses.
    if (config.load(resources_, "Screens/SelectCharacter/Data.ini") != Result::ok ||
        config.number("INFO", "NUMSELECTIONS", count) != Result::ok || count < 1 || count > 256)
        throw std::runtime_error("Trackviewer cannot load the original character catalog");
    for (int i = 0; i < int(count); ++i) {
        const auto name = config.value("SELECTION" + std::to_string(i), "VALUE");
        if (name.empty())
            continue;
        Configuration character;
        std::string model = name;
        if (character.load(resources_, "Characters/" + name + "/Data.ini") == Result::ok) {
            const auto selected = character.value("INFO", "VEHICLE");
            if (!selected.empty())
                model = selected;
        }
        std::vector<std::byte> bytes;
        if (resources_.read("Cars/" + model + "/Body/SpatialObject.msh", bytes) == Result::ok &&
            !contains(cars_, model))
            cars_.push_back(model);
    }
    // Original character and vehicle names differ in some installations.
    for (const auto& [path, unused] : resources_.entries()) {
        constexpr std::string_view suffix = "/BODY/SPATIALOBJECT.MSH";
        if (path.starts_with("CARS/") && path.ends_with(suffix)) {
            const auto name = path.substr(5, path.size() - 5 - suffix.size());
            if (name.find('/') == std::string::npos && !contains(cars_, name))
                cars_.push_back(name);
        }
    }
    if (tracks_.empty() || cars_.empty())
        throw std::runtime_error("No original tracks or vehicles are available");
    std::sort(cars_.begin(), cars_.end());
    if (config.load(resources_, "Cars/Shared/Tires/Data.ini") == Result::ok &&
        config.number("ORDERING", "NUMITEMS", count) == Result::ok && count > 0 && count <= 256) {
        for (int i = 0; i < int(count); ++i)
            tire_types_.push_back(config.value("ORDERING", "ITEM" + std::to_string(i)));
    }
    if (tire_types_.empty())
        throw std::runtime_error("Original tire catalog is unavailable");
    refresh_layouts();
}
void TrackViewerController::load_world() {
    renderer_.select_race_pipeline(document_.track);
    auto world = std::make_unique<RacePresentation>(renderer_.scene_state());
    std::string error;
    if (world->load(resources_, document_.track, "", error) != Result::ok)
        throw std::runtime_error(error);
    world_ = std::move(world);
    renderer_.set_interpolation_enabled(false);
    renderer_.set_hud_visible(false);
    RaceRoute course;
    if (course.load(resources_, document_.track, error) == Result::ok)
        renderer_.set_ground_course(course, world_->collision());
    renderer_.reset_interpolation();
}
TrackViewerController::Visual TrackViewerController::make_visual(const TrackViewerVehicle& car) {
    auto scene = std::make_unique<GodotFrontendScene>(resources_, renderer_.scene_state());
    VehicleDamageVisuals damage;
    std::optional<VehicleDamageVisualState> damage_state;
    std::string error;
    const bool damaged =
        std::any_of(car.damage.begin(), car.damage.end(), [](float n) { return n > 0; });
    if (damaged) {
        if (damage.load(resources_, car.model, car.loadout.paint_job, error) != Result::ok)
            throw std::runtime_error(error);
        // Editor-authored damage uses actual body samples and the recovered collision operation.
        // This is an artistic preview, not a claim about a particular collision history.
        ParticleRandom random(car.damage_seed);
        const auto& body = damage.body_lod(0);
        std::array<std::vector<Vec3>, 4> sides;
        float width = .1f, length = .1f;
        for (const auto& part : body.parts)
            for (const auto p : part.positions) {
                width = std::max(width, std::abs(p.x));
                length = std::max(length, std::abs(p.z));
                const auto side =
                    std::abs(p.z) > std::abs(p.x) ? (p.z > 0 ? 0 : 2) : (p.x > 0 ? 1 : 3);
                sides[side].push_back(p);
            }
        constexpr std::array<Vec3, 4> forces{{{0, 0, -1}, {-1, 0, 0}, {0, 0, 1}, {1, 0, 0}}};
        for (std::size_t side = 0; side < 4; ++side) {
            if (car.damage[side] == 0)
                continue;
            const auto& samples = sides[side];
            for (std::size_t n = 0; n < samples.size();
                 n += std::max<std::size_t>(1, samples.size() / 24)) {
                VehicleDamageVisualContact contact;
                const auto force = vector(forces[side]) * (car.damage[side] * 15000.f);
                contact.force = point(force);
                contact.world_point = samples[n];
                contact.front_direction = {0, 0, 1};
                contact.mass_kg = 1000;
                contact.width = width + .1f;
                contact.length = length + .1f;
                if (damage.collision(contact, random) != Result::ok)
                    throw std::runtime_error("Cannot create the vehicle damage preview");
            }
        }
        damage_state = damage.capture_state();
    }
    if (scene->load_vehicle_preview(car.model, car.loadout, damage_state ? &*damage_state : nullptr,
                                    error) != Result::ok)
        throw std::runtime_error(error);
    const auto bounds = scene->preview_bounds();
    return {car.id, std::move(scene), bounds};
}
void TrackViewerController::refresh_visual(std::size_t index) {
    auto next = make_visual(document_.vehicles.at(index));
    visuals_.at(index) = std::move(next);
}
void TrackViewerController::update_presentation() {
    const auto frame = original_camera_frame(document_.eye, {}, document_.yaw, document_.pitch);
    auto& state = renderer_.scene_state();
    state.set_camera(frame.transform, document_.fov);
    world_->configure_view_at(document_.eye);
    for (std::size_t i = 0; i < visuals_.size(); ++i) {
        const auto& car = document_.vehicles[i];
        visuals_[i].scene->pose_vehicle_preview(
            original_vehicle_transform(car.position, car.angles.x, car.angles.y, car.angles.z),
            document_.eye, car.visible);
    }
    renderer_.present_interpolated(1);
    renderer_.present_water(document_.seconds);
    godot::RenderingServer::get_singleton()->global_shader_parameter_set("trackview_seconds",
                                                                         document_.seconds);
}
void TrackViewerController::tick(double delta, bool focused) {
    try {
        if (!focused)
            focus_lost();
        if (pending_ != Pending::none && !dirty_ && !capture_.active) {
            try {
                execute_pending();
            } catch (const std::exception& error) {
                status_ = error.what();
                pending_ = Pending::none;
            }
        }
        if (!capture_.active) {
            if (playing_) {
                const auto dt = std::max(0.0, delta);
                document_.seconds += dt;
                world_->set_track_preview_time(static_cast<float>(document_.seconds));
            }
            if (flying_ && focused) {
                const auto yaw = document_.yaw * kRadians, pitch = document_.pitch * kRadians;
                const godot::Vector3 forward(std::sin(yaw) * std::cos(pitch), std::sin(pitch),
                                             std::cos(yaw) * std::cos(pitch));
                const godot::Vector3 right(std::cos(yaw), 0, -std::sin(yaw));
                auto movement =
                    forward * float(keys_.contains(godot::KEY_W) - keys_.contains(godot::KEY_S)) +
                    right * float(keys_.contains(godot::KEY_D) - keys_.contains(godot::KEY_A)) +
                    godot::Vector3(
                        0, float(keys_.contains(godot::KEY_E) - keys_.contains(godot::KEY_Q)), 0);
                if (movement.length_squared() > 0) {
                    const auto multiplier = keys_.contains(godot::KEY_SHIFT)  ? 4.f
                                            : keys_.contains(godot::KEY_CTRL) ? .2f
                                                                              : 1.f;
                    document_.eye =
                        point(vector(document_.eye) +
                              movement.normalized() * speed_ * multiplier * std::min(delta, .1));
                }
            }
        }
        update_dirty();
        update_presentation();
        overlay_.ui().hidden = hidden_ || capture_.active;
    } catch (const std::exception& error) {
        status_ = error.what();
        if (capture_.active)
            finish_capture(status_);
        if (!edit_before_.is_empty()) {
            const auto previous = edit_before_;
            edit_before_.clear();
            try {
                restore(previous);
            } catch (...) {
                exit_requested_ = true;
            }
        }
    }
}
void TrackViewerController::focus_selected() {
    Vec3 center = world_->collision().spawn().position;
    float radius = 8;
    if (selected_ >= 0 && std::size_t(selected_) < document_.vehicles.size()) {
        center = document_.vehicles[selected_].position;
        const auto bounds = visuals_[selected_].bounds;
        radius = std::max(4.f, float((vector(bounds[1]) - vector(bounds[0])).length()) * 1.7f);
    }
    document_.eye = {center.x + radius * .65f, center.y + radius * .4f, center.z - radius};
    const auto direction = (vector(center) - vector(document_.eye)).normalized();
    document_.yaw = std::atan2(direction.x, direction.z) / kRadians;
    document_.pitch = std::asin(direction.y) / kRadians;
}
void TrackViewerController::ground_vehicle(std::size_t index) {
    auto& car = document_.vehicles.at(index);
    const auto ground =
        world_->collision().sample({car.position.x, car.position.y + 3, car.position.z});
    if (!ground.hit) {
        status_ = "No ground at this position; height was preserved.";
        return;
    }
    const auto rotation =
        pose(original_vehicle_transform({}, car.angles.x, car.angles.y, car.angles.z));
    float bottom = 1e9f;
    const auto& bounds = visuals_.at(index).bounds;
    for (int i = 0; i < 8; ++i)
        bottom = std::min(bottom, float(rotation
                                            .xform({i & 1 ? bounds[0].x : bounds[1].x,
                                                    i & 2 ? bounds[0].y : bounds[1].y,
                                                    i & 4 ? bounds[0].z : bounds[1].z})
                                            .y));
    car.position.y = ground.point.y - bottom + .02f;
}
void TrackViewerController::add_vehicle(std::string_view model) {
    if (document_.vehicles.size() >= 64)
        throw std::runtime_error("Trackviewer supports up to 64 vehicles");
    begin_edit();
    TrackViewerVehicle car;
    car.id = next_id_++;
    car.model = model;
    car.loadout.paint_job = 1;
    car.position = world_->collision().spawn().position;
    car.position.x += float(document_.vehicles.size()) * 3;
    car.angles.x = world_->collision().spawn().heading_degrees;
    auto visual = make_visual(car);
    document_.vehicles.push_back(std::move(car));
    visuals_.push_back(std::move(visual));
    selected_ = static_cast<int>(visuals_.size()) - 1;
    ground_vehicle(selected_);
    end_edit();
}
void TrackViewerController::duplicate_selected() {
    if (selected_ < 0 || document_.vehicles.size() >= 64)
        return;
    begin_edit();
    auto car = document_.vehicles.at(selected_);
    car.id = next_id_++;
    car.position.x += 3;
    auto visual = make_visual(car);
    document_.vehicles.push_back(std::move(car));
    visuals_.push_back(std::move(visual));
    selected_ = static_cast<int>(visuals_.size()) - 1;
    end_edit();
}
void TrackViewerController::delete_selected() {
    if (selected_ < 0)
        return;
    begin_edit();
    document_.vehicles.erase(document_.vehicles.begin() + selected_);
    visuals_.erase(visuals_.begin() + selected_);
    selected_ = document_.vehicles.empty() ? -1 : std::min(selected_, int(visuals_.size()) - 1);
    end_edit();
}
bool TrackViewerController::enhanced() const {
    return graphics_.current_settings().pipeline == GraphicsPipeline::enhanced;
}
bool TrackViewerController::switch_pipeline(bool value) {
    auto settings = graphics_.current_settings();
    settings.pipeline = value ? GraphicsPipeline::enhanced : GraphicsPipeline::original;
    if (graphics_.apply_live(settings) != Result::ok) {
        status_ = graphics_.last_error();
        return false;
    }
    auto& controls = renderer_.classic_controls();
    controls.enhanced = value;
    controls.view = 0;
    controls.changed = true;
    renderer_.sync_classic_controls();
    status_ = value ? "Viewing Enhanced." : "Viewing Original.";
    return true;
}
void TrackViewerController::begin_edit() {
    if (edit_before_.is_empty())
        edit_before_ = serialize();
}
void TrackViewerController::end_edit() {
    if (edit_before_.is_empty())
        return;
    if (!same(edit_before_, serialize()))
        remember(edit_before_);
    edit_before_.clear();
    update_dirty();
}
void TrackViewerController::remember(const godot::Dictionary& previous) {
    undo_.push_back(previous.duplicate(true));
    if (undo_.size() > 100)
        undo_.erase(undo_.begin());
    redo_.clear();
}
void TrackViewerController::undo(bool redo) {
    auto& source = redo ? redo_ : undo_;
    auto& destination = redo ? undo_ : redo_;
    if (source.empty())
        return;
    const auto current = serialize();
    restore(source.back());
    source.pop_back();
    destination.push_back(current);
    status_ = redo ? "Redone." : "Undone.";
}
godot::Dictionary TrackViewerController::serialize() const {
    godot::Dictionary data;
    data["version"] = 1;
    data["track"] = text(document_.track);
    data["eye"] = array(document_.eye);
    data["yaw"] = document_.yaw;
    data["pitch"] = document_.pitch;
    data["fov"] = document_.fov;
    data["seconds"] = document_.seconds;
    data["enhanced"] = enhanced();
    const auto settings = graphics_.current_settings();
    godot::Dictionary quality;
    quality["shadows"] = settings.enhanced.shadows;
    quality["local_lights"] = settings.enhanced.local_lights;
    quality["fog"] = settings.enhanced.fog;
    quality["glow"] = settings.enhanced.glow;
    quality["shafts"] = settings.enhanced.shafts;
    quality["aa"] = int(settings.aa);
    quality["render_scale"] = settings.render_scale;
    quality["texture_quality"] = int(settings.texture_quality);
    quality["texture_filtering"] = int(settings.texture_filtering);
    quality["car_detail"] = settings.car_detail;
    quality["tree_shader"] = settings.tree_shader;
    data["quality"] = quality;
    godot::Array cars;
    for (const auto& car : document_.vehicles) {
        godot::Dictionary item;
        item["id"] = int64_t(car.id);
        item["model"] = text(car.model);
        item["position"] = array(car.position);
        item["angles"] = array(car.angles);
        item["visible"] = car.visible;
        item["paint"] = car.loadout.paint_job;
        item["tire_type"] = text(car.loadout.tires.type);
        item["tire_quality"] = text(car.loadout.tires.quality);
        item["damage_seed"] = int64_t(car.damage_seed);
        godot::Array weapons, damage;
        for (const auto& weapon : car.loadout.weapons)
            weapons.push_back(text(weapon));
        for (const auto value : car.damage)
            damage.push_back(value);
        item["weapons"] = weapons;
        item["damage"] = damage;
        cars.push_back(item);
    }
    data["vehicles"] = cars;
    const auto& g = renderer_.classic_controls();
    godot::Dictionary profile;
    for (const auto p : kClassicParameters)
        profile[p.key] = g.*p.member;
    for (const auto p : kVfxParameters)
        profile[p.key] = g.*p.member;
    for (const auto p : kGroundParameters)
        profile[p.key] = g.*p.member;
    for (const auto p : kClassicSwitches)
        profile[p.label] = g.*p.member;
    for (const auto p : kVfxSwitches)
        profile[p.label] = g.*p.member;
    for (const auto p : kClassicColours)
        profile[p.key] = array({(g.*p.member)[0], (g.*p.member)[1], (g.*p.member)[2]});
    profile["filtering"] = g.filtering;
    profile["shadow_resolution"] = g.shadow_resolution;
    profile["ao_quality"] = g.ao_quality;
    profile["sun_disc"] = g.sun_disc;
    data["profile"] = profile;
    return data;
}
TrackViewerDocument TrackViewerController::parse(const godot::Dictionary& data) const {
    if (number(data.get("version", 0), 1, 1) != 1)
        throw std::runtime_error("Unsupported layout version");
    TrackViewerDocument result;
    result.track = string(data.get("track", {}));
    if (!contains(tracks_, result.track))
        throw std::runtime_error("Layout track is unavailable: " + result.track);
    result.eye = read_vector(data.get("eye", {}));
    result.yaw = number(data.get("yaw", {}), -1e7, 1e7);
    result.pitch = number(data.get("pitch", {}), -89, 89);
    result.fov = number(data.get("fov", {}), 15, 120);
    number(data.get("seconds", {}), 0, 1e9);
    result.seconds = data["seconds"];
    boolean(data.get("enhanced", {}));
    if (data.get("vehicles", {}).get_type() != godot::Variant::ARRAY)
        throw std::runtime_error("Missing layout vehicles");
    const godot::Array vehicles = data["vehicles"];
    if (vehicles.size() > 64)
        throw std::runtime_error("Too many vehicles in layout");
    std::set<std::uint64_t> ids;
    for (int i = 0; i < vehicles.size(); ++i) {
        if (vehicles[i].get_type() != godot::Variant::DICTIONARY)
            throw std::runtime_error("Invalid layout vehicle");
        const godot::Dictionary item = vehicles[i];
        TrackViewerVehicle car;
        car.id = integer(item.get("id", {}), 1, 1e7);
        if (!ids.insert(car.id).second)
            throw std::runtime_error("Duplicate layout vehicle identity");
        car.model = string(item.get("model", {}));
        if (!contains(cars_, car.model))
            throw std::runtime_error("Layout vehicle is unavailable: " + car.model);
        car.position = read_vector(item.get("position", {}));
        car.angles = read_vector(item.get("angles", {}));
        car.visible = boolean(item.get("visible", {}));
        car.loadout.paint_job = int(integer(item.get("paint", {}), 0, 6));
        car.loadout.tires = {string(item.get("tire_type", {})),
                             string(item.get("tire_quality", {}))};
        if (!contains(tire_types_, car.loadout.tires.type))
            throw std::runtime_error("Unknown layout tires");
        if (car.loadout.tires.quality.find_first_of("/\\:") != std::string::npos ||
            car.loadout.tires.quality.find("..") != std::string::npos)
            throw std::runtime_error("Invalid tire quality");
        car.damage_seed =
            static_cast<std::uint32_t>(integer(item.get("damage_seed", {}), 0, 4294967295.0));
        if (item.get("weapons", {}).get_type() != godot::Variant::ARRAY ||
            item.get("damage", {}).get_type() != godot::Variant::ARRAY)
            throw std::runtime_error("Missing layout appearance");
        const godot::Array weapons = item["weapons"], damage = item["damage"];
        if (weapons.size() != 3 || damage.size() != 4)
            throw std::runtime_error("Invalid layout appearance");
        for (int slot = 0; slot < 3; ++slot) {
            car.loadout.weapons[slot] = string(weapons[slot]);
            const auto* weapon = find_weapon_descriptor(car.loadout.weapons[slot]);
            if (!car.loadout.weapons[slot].empty() && (!weapon || int(weapon->slot) != slot))
                throw std::runtime_error("Invalid weapon slot in layout");
        }
        for (int side = 0; side < 4; ++side)
            car.damage[side] = number(damage[side], 0, 1);
        result.vehicles.push_back(std::move(car));
    }
    return result;
}
void TrackViewerController::restore(const godot::Dictionary& data) {
    auto next = parse(data);
    const auto previous_settings = graphics_.current_settings();
    auto settings = previous_settings;
    if (data.has("quality")) {
        if (data["quality"].get_type() != godot::Variant::DICTIONARY)
            throw std::runtime_error("Invalid rendering quality");
        const godot::Dictionary quality = data["quality"];
        settings.enhanced.shadows = int(integer(quality.get("shadows", {}), 0, 2));
        settings.enhanced.local_lights = int(integer(quality.get("local_lights", {}), 0, 2));
        settings.enhanced.fog = int(integer(quality.get("fog", {}), 0, 2));
        settings.enhanced.glow = int(integer(quality.get("glow", {}), 0, 2));
        settings.enhanced.shafts = int(integer(quality.get("shafts", {}), 0, 2));
        settings.aa = static_cast<AntiAliasing>(integer(quality.get("aa", {}), 0, 4));
        settings.render_scale = number(quality.get("render_scale", {}), .5, 1);
        settings.texture_quality =
            static_cast<TextureQuality>(integer(quality.get("texture_quality", {}), 0, 2));
        settings.texture_filtering = static_cast<TextureFiltering>(
            integer(quality.get("texture_filtering", int(settings.texture_filtering)), 0, 4));
        settings.car_detail = int(integer(quality.get("car_detail", {}), 0, 2));
        settings.tree_shader = boolean(quality.get("tree_shader", {}));
    }
    // Validate all profile fields and assets before replacing the user's document.
    if (data.get("profile", {}).get_type() != godot::Variant::DICTIONARY)
        throw std::runtime_error("Missing rendering profile");
    const godot::Dictionary profile = data["profile"];
    auto controls = renderer_.classic_controls();
    for (const auto p : kClassicParameters)
        controls.*p.member = number(profile.get(p.key, {}), p.low, p.high);
    for (const auto p : kVfxParameters)
        controls.*p.member = number(profile.get(p.key, {}), p.low, p.high);
    for (const auto p : kGroundParameters)
        controls.*p.member = number(profile.get(p.key, {}), p.low, p.high);
    for (const auto p : kClassicSwitches)
        controls.*p.member = boolean(profile.get(p.label, {}));
    for (const auto p : kVfxSwitches)
        controls.*p.member = boolean(profile.get(p.label, {}));
    for (const auto p : kClassicColours) {
        const auto colour = read_vector(profile.get(p.key, {}));
        controls.*p.member = {std::clamp(colour.x, 0.f, 1.f), std::clamp(colour.y, 0.f, 1.f),
                              std::clamp(colour.z, 0.f, 1.f)};
    }
    controls.filtering = int(integer(profile.get("filtering", {}), 0, 4));
    controls.shadow_resolution = int(integer(profile.get("shadow_resolution", {}), 256, 8192));
    controls.ao_quality = int(integer(profile.get("ao_quality", {}), 0, 4));
    controls.sun_disc = boolean(profile.get("sun_disc", controls.sun_disc));
    if ((controls.shadow_resolution & (controls.shadow_resolution - 1)) != 0)
        throw std::runtime_error("Shadow resolution must be a power of two");
    const godot::Dictionary saved_quality = data.get("quality", godot::Dictionary());
    if (!saved_quality.has("texture_filtering"))
        settings.texture_filtering = static_cast<TextureFiltering>(controls.filtering);
    std::vector<Visual> new_visuals;
    for (const auto& car : next.vehicles)
        new_visuals.push_back(make_visual(car));
    if (graphics_.apply_live(settings) != Result::ok)
        throw std::runtime_error(graphics_.last_error());
    if (next.track != document_.track) {
        auto world = std::make_unique<RacePresentation>(renderer_.scene_state());
        std::string error;
        const auto environment = renderer_.scene_state().environment;
        const auto sky = renderer_.scene_state().sky;
        if (world->load(resources_, next.track, "", error) != Result::ok) {
            renderer_.scene_state().environment = environment;
            renderer_.scene_state().sky = sky;
            graphics_.apply_live(previous_settings);
            throw std::runtime_error(error);
        }
        world_ = std::move(world);
        renderer_.select_race_pipeline(next.track);
        baseline_profile_ = renderer_.classic_controls();
        baseline_quality_ = graphics_.current_settings();
        RaceRoute route;
        if (route.load(resources_, next.track, error) == Result::ok)
            renderer_.set_ground_course(route, world_->collision());
    }
    // Track animation is restored from zero, without advancing physics.
    if (!profile.has("sun_disc"))
        controls.sun_disc = baseline_profile_.sun_disc;
    world_->set_track_preview_time(static_cast<float>(next.seconds));
    document_ = std::move(next);
    visuals_ = std::move(new_visuals);
    for (const auto& car : document_.vehicles)
        next_id_ = std::max(next_id_, car.id + 1);
    selected_ =
        document_.vehicles.empty() ? -1 : std::clamp(selected_, 0, int(visuals_.size()) - 1);
    controls.track = document_.track;
    renderer_.classic_controls() = controls;
    if (!switch_pipeline(boolean(data["enhanced"])))
        throw std::runtime_error(status_);
    update_presentation();
    update_dirty();
}
void TrackViewerController::update_dirty() { dirty_ = !same(saved_, serialize()); }
void TrackViewerController::refresh_layouts() {
    layouts_.clear();
    const auto directory = godot::DirAccess::open("user://trackviewer/layouts");
    if (directory.is_null())
        return;
    const auto files = directory->get_files();
    for (int i = 0; i < files.size(); ++i)
        if (files[i].ends_with(".json"))
            layouts_.push_back(files[i].get_basename().utf8().get_data());
}
bool TrackViewerController::save() {
    const auto name = text(layout_name_.data()).strip_edges();
    if (name.is_empty() || !name.is_valid_filename() || name.contains("..")) {
        status_ = "Enter a valid layout name.";
        return false;
    }
    const godot::String directory = "user://trackviewer/layouts/";
    if (godot::DirAccess::make_dir_recursive_absolute(directory) != godot::OK) {
        status_ = "Cannot create the layout directory.";
        return false;
    }
    const auto path = directory + name + ".json";
    const auto temporary = path + godot::String(".tmp");
    auto file = godot::FileAccess::open(temporary, godot::FileAccess::WRITE);
    if (file.is_null()) {
        status_ = "Cannot write the layout.";
        return false;
    }
    const auto data = serialize();
    file->store_string(godot::JSON::stringify(data, "  "));
    file->flush();
    const auto result = file->get_error();
    file.unref();
    if (result != godot::OK || godot::DirAccess::rename_absolute(temporary, path) != godot::OK) {
        status_ = "Layout save failed; the previous saved layout was preserved.";
        return false;
    }
    saved_ = data;
    update_dirty();
    refresh_layouts();
    status_ = "Saved " + std::string(path.utf8().get_data());
    return true;
}
void TrackViewerController::request(Pending pending, std::string value) {
    pending_ = pending;
    pending_value_ = std::move(value);
}
void TrackViewerController::execute_pending() {
    if (pending_ == Pending::exit) {
        exit_requested_ = true;
        pending_ = Pending::none;
        return;
    }
    if (pending_ == Pending::load) {
        const auto path = "user://trackviewer/layouts/" + text(pending_value_) + ".json";
        godot::Ref<godot::JSON> json;
        json.instantiate();
        if (json->parse(godot::FileAccess::get_file_as_string(path)) != godot::OK ||
            json->get_data().get_type() != godot::Variant::DICTIONARY)
            throw std::runtime_error("Cannot read layout JSON; current layout was preserved");
        restore(json->get_data());
        saved_ = serialize();
        std::snprintf(layout_name_.data(), layout_name_.size(), "%s", pending_value_.c_str());
        status_ = "Loaded layout: " + pending_value_;
    } else if (pending_ == Pending::track) {
        auto candidate = serialize();
        candidate["track"] = text(pending_value_);
        candidate["vehicles"] = godot::Array();
        candidate["seconds"] = 0.;
        restore(candidate);
        focus_selected();
        saved_ = serialize();
        std::strcpy(layout_name_.data(), "Untitled");
        status_ = "Loaded track: " + document_.track;
    }
    undo_.clear();
    redo_.clear();
    pending_ = Pending::none;
    update_dirty();
}
void TrackViewerController::focus_lost() {
    flying_ = false;
    keys_.clear();
    if (dragging_)
        end_edit();
    dragging_ = false;
    godot::Input::get_singleton()->set_mouse_mode(godot::Input::MOUSE_MODE_VISIBLE);
}
bool TrackViewerController::plane_point(godot::Vector2 screen, float height, Vec3& hit) const {
    auto* camera =
        godot::Object::cast_to<godot::Camera3D>(host_.get_node_or_null("Presentation/Camera"));
    if (!camera)
        return false;
    const auto origin = reflected(camera->project_ray_origin(screen));
    const auto direction = reflected(camera->project_ray_normal(screen));
    if (std::abs(direction.y) < .0001f)
        return false;
    const auto t = (height - origin.y) / direction.y;
    if (t <= 0 || t > 100000)
        return false;
    hit = point(origin + direction * t);
    return true;
}
int TrackViewerController::pick_vehicle(godot::Vector2 screen) const {
    auto* camera =
        godot::Object::cast_to<godot::Camera3D>(host_.get_node_or_null("Presentation/Camera"));
    if (!camera)
        return -1;
    const auto origin = reflected(camera->project_ray_origin(screen));
    const auto direction = reflected(camera->project_ray_normal(screen));
    float nearest = 100000;
    int selected = -1;
    const auto& state = renderer_.scene_state();
    for (std::size_t i = 0; i < visuals_.size(); ++i) {
        if (!document_.vehicles[i].visible)
            continue;
        const auto& car = document_.vehicles[i];
        const auto local =
            pose(original_vehicle_transform(car.position, car.angles.x, car.angles.y, car.angles.z))
                .affine_inverse();
        const auto& bounds = visuals_[i].bounds;
        if (!godot::AABB(vector(bounds[0]), vector(bounds[1]) - vector(bounds[0]))
                 .intersects_ray(local.xform(origin), local.basis.xform(direction)))
            continue;
        for (const auto id : visuals_[i].scene->preview_entities()) {
            const auto& entity = state.entities.at(id.value);
            if (!entity.visible)
                continue;
            const auto transform = pose(entity.pose);
            const auto& mesh = state.meshes.at(entity.mesh.value);
            for (std::size_t n = 0; n + 2 < mesh.indices.size(); n += 3)
                if (ray_triangle(
                        origin, direction, transform.xform(vector(mesh.positions[mesh.indices[n]])),
                        transform.xform(vector(mesh.positions[mesh.indices[n + 1]])),
                        transform.xform(vector(mesh.positions[mesh.indices[n + 2]])), nearest))
                    selected = static_cast<int>(i);
        }
    }
    return selected;
}
void TrackViewerController::input(const godot::Ref<godot::InputEvent>& event) {
    const godot::Ref<godot::InputEventKey> key = event;
    if (capture_.active) {
        if (key.is_valid() && key->is_pressed() && key->get_keycode() == godot::KEY_ESCAPE)
            finish_capture("Capture cancelled.");
        return;
    }
    if (key.is_valid()) {
        const int code = key->get_physical_keycode() == godot::KEY_NONE
                             ? key->get_keycode()
                             : key->get_physical_keycode();
        if (!key->is_pressed())
            keys_.erase(code);
        else if (flying_)
            keys_.insert(code);
        const bool text_input = ImGui::GetIO().WantTextInput;
        if (!hidden_ && !flying_)
            overlay_.input(event, true);
        if (!key->is_pressed() || key->is_echo() || text_input)
            return;
        if (code == godot::KEY_F8 || code == godot::KEY_QUOTELEFT) {
            hidden_ = false;
            overlay_.ui().show_console = !overlay_.ui().show_console;
            overlay_.ui().set_collapsed(false);
        } else if (code == godot::KEY_TAB)
            hidden_ = !hidden_;
        else if (code == godot::KEY_ESCAPE) {
            if (flying_)
                focus_lost();
            else if (hidden_)
                hidden_ = false;
            else if (overlay_.ui().show_console)
                overlay_.ui().show_console = false;
            else
                request(Pending::exit);
        } else if (code == godot::KEY_F12)
            begin_capture(key->is_shift_pressed());
        else if (!flying_) {
            if (code == godot::KEY_P)
                switch_pipeline(!enhanced());
            else if (code == godot::KEY_F)
                focus_selected();
            else if (code == godot::KEY_T)
                rotate_tool_ = false;
            else if (code == godot::KEY_R)
                rotate_tool_ = true;
            else if (code == godot::KEY_DELETE)
                delete_selected();
            else if (key->is_ctrl_pressed() && code == godot::KEY_D)
                duplicate_selected();
            else if (key->is_ctrl_pressed() && code == godot::KEY_Z)
                undo(key->is_shift_pressed());
            else if (key->is_ctrl_pressed() && code == godot::KEY_Y)
                undo(true);
            else if (key->is_ctrl_pressed() && code == godot::KEY_S)
                save();
            else if (key->is_ctrl_pressed() && code == godot::KEY_O)
                show_files_ = true;
        }
        return;
    }
    const godot::Ref<godot::InputEventMouseButton> button = event;
    const godot::Ref<godot::InputEventMouseMotion> motion = event;
    if (button.is_valid()) {
        mouse_ = button->get_position();
        const auto index = button->get_button_index();
        if (index == godot::MOUSE_BUTTON_RIGHT) {
            if (!button->is_pressed()) {
                flying_ = false;
                keys_.clear();
                focus_lost();
                overlay_.input(event, true);
            } else if (hidden_ || !overlay_.ui().hit_test(mouse_.x, mouse_.y)) {
                flying_ = true;
                ignore_motion_ = true;
                keys_.clear();
                if (godot::DisplayServer::get_singleton()->get_name() != "headless")
                    godot::Input::get_singleton()->set_mouse_mode(
                        godot::Input::MOUSE_MODE_CAPTURED);
            } else
                overlay_.input(event, true);
            return;
        }
        if ((flying_ || hidden_ || !overlay_.ui().hit_test(mouse_.x, mouse_.y)) &&
            button->is_pressed() &&
            (index == godot::MOUSE_BUTTON_WHEEL_UP || index == godot::MOUSE_BUTTON_WHEEL_DOWN)) {
            const bool fov = (wheel_mode_ == 0) != button->is_shift_pressed();
            if (fov)
                document_.fov =
                    std::clamp(document_.fov + (index == godot::MOUSE_BUTTON_WHEEL_UP ? -2.f : 2.f),
                               15.f, 120.f);
            else
                speed_ = std::clamp(speed_ * (index == godot::MOUSE_BUTTON_WHEEL_UP ? 1.25f : .8f),
                                    .1f, 2000.f);
            return;
        }
        if (index == godot::MOUSE_BUTTON_LEFT && !button->is_pressed() && dragging_) {
            dragging_ = false;
            end_edit();
            return;
        }
        if (!hidden_ && overlay_.ui().hit_test(mouse_.x, mouse_.y)) {
            overlay_.input(event, true);
            return;
        }
        if (index == godot::MOUSE_BUTTON_LEFT && button->is_pressed() && !hidden_) {
            selected_axis_ = hit_gizmo(mouse_);
            const auto picked = selected_axis_ >= 0 ? selected_ : pick_vehicle(mouse_);
            selected_ = picked;
            if (picked >= 0) {
                dragging_ = true;
                begin_edit();
                drag_mouse_ = mouse_;
                drag_position_ = document_.vehicles[picked].position;
                drag_angles_ = document_.vehicles[picked].angles;
                drag_height_ = drag_position_.y;
            }
        }
    } else if (motion.is_valid()) {
        mouse_ = motion->get_position();
        if (flying_) {
            if (ignore_motion_) {
                ignore_motion_ = false;
                return;
            }
            const auto relative = motion->get_screen_relative();
            document_.yaw += relative.x * sensitivity_;
            document_.pitch =
                std::clamp(document_.pitch - float(relative.y) * sensitivity_, -89.f, 89.f);
        } else if (dragging_ && selected_ >= 0) {
            auto& car = document_.vehicles[selected_];
            const auto movement = mouse_ - drag_mouse_;
            if (rotate_tool_) {
                car.angles = drag_angles_;
                // Heading, pitch and roll correspond to world Y, X and Z.
                const int component = selected_axis_ == 0 ? 1 : selected_axis_ == 2 ? 2 : 0;
                const auto angle = float(movement.x - movement.y) * .4f;
                if (component == 0)
                    car.angles.x += angle;
                else if (component == 1)
                    car.angles.y += angle;
                else
                    car.angles.z += angle;
            } else if (selected_axis_ == 1) {
                const auto distance = (vector(car.position) - vector(document_.eye)).length();
                car.position.y = drag_position_.y - movement.y * distance * .0015f;
            } else {
                Vec3 start, current;
                if (plane_point(drag_mouse_, drag_height_, start) &&
                    plane_point(mouse_, drag_height_, current)) {
                    car.position = point(vector(drag_position_) + vector(current) - vector(start));
                    if (selected_axis_ == 0)
                        car.position.z = drag_position_.z;
                    if (selected_axis_ == 2)
                        car.position.x = drag_position_.x;
                    if (snap_)
                        ground_vehicle(selected_);
                }
            }
        } else if (!hidden_)
            overlay_.input(event, true);
    }
}
godot::Dictionary TrackViewerController::debug_state() const {
    auto data = serialize();
    data["dirty"] = dirty_;
    data["capturing"] = capture_.active;
    data["hidden"] = hidden_;
    data["flying"] = flying_;
    data["selected"] = selected_;
    data["status"] = text(status_);
    data["undo_count"] = int(undo_.size());
    data["wheel_mode"] = wheel_mode_;
    data["fly_speed"] = speed_;
    data["ui_positions"] = ui_positions_;
    data["entity_count"] = int(renderer_.scene_state().entities.size());
    data["native_resources"] = int(renderer_.live_rids());
    data["capture_directory"] = capture_.directory;
    godot::Array tracks, models, geometry, paint;
    for (const auto& track : tracks_)
        tracks.push_back(text(track));
    for (const auto& car : cars_)
        models.push_back(text(car));
    data["tracks"] = tracks;
    data["models"] = models;
    const auto& state = renderer_.scene_state();
    for (const auto& visual : visuals_) {
        std::uint64_t geometry_hash = 1469598103934665603ULL, paint_hash = geometry_hash;
        const auto mix = [](std::uint64_t& hash, std::uint32_t v) {
            hash = (hash ^ v) * 1099511628211ULL;
        };
        for (const auto id : visual.scene->preview_entities()) {
            const auto& mesh = state.meshes.at(state.entities.at(id.value).mesh.value);
            for (const auto p : mesh.positions) {
                mix(geometry_hash, std::bit_cast<std::uint32_t>(p.x));
                mix(geometry_hash, std::bit_cast<std::uint32_t>(p.y));
                mix(geometry_hash, std::bit_cast<std::uint32_t>(p.z));
            }
            const auto texture = state.materials.at(mesh.material.value).texture;
            for (const auto b : state.textures.at(texture.value).bytes)
                mix(paint_hash, std::to_integer<unsigned>(b));
        }
        geometry.push_back(godot::String::num_uint64(geometry_hash));
        paint.push_back(godot::String::num_uint64(paint_hash));
    }
    data["geometry_hashes"] = geometry;
    data["paint_hashes"] = paint;
    return data;
}
bool TrackViewerController::debug_action(const godot::Dictionary& action) {
    try {
        if (capture_.active)
            return false;
        const godot::String operation = action.get("op", "");
        if (operation == "add")
            add_vehicle(string(action.get("model", text(cars_.front()))));
        else if (operation == "duplicate")
            duplicate_selected();
        else if (operation == "delete")
            delete_selected();
        else if (operation == "undo")
            undo(false);
        else if (operation == "redo")
            undo(true);
        else if (operation == "reset_graphics")
            reset_graphics();
        else if (operation == "pipeline")
            return switch_pipeline(boolean(action["enhanced"]));
        else if (operation == "capture")
            begin_capture(action.get("pair", false));
        else if (operation == "save") {
            const auto name = string(action.get("name", "Fixture"));
            std::snprintf(layout_name_.data(), layout_name_.size(), "%s", name.c_str());
            return save();
        } else if (operation == "restore")
            restore(action["document"]);
        else if (operation == "load") {
            request(Pending::load, string(action["name"]));
            execute_pending();
        } else if (operation == "track") {
            request(Pending::track, string(action["track"]));
            execute_pending();
        } else if (operation == "exit")
            exit_requested_ = true;
        else if (operation == "select")
            selected_ = int(number(action["index"], 0, document_.vehicles.size() - 1));
        else if (operation == "edit" && selected_ >= 0) {
            begin_edit();
            auto& car = document_.vehicles.at(selected_);
            if (action.has("position"))
                car.position = read_vector(action["position"]);
            if (action.has("angles"))
                car.angles = read_vector(action["angles"]);
            if (action.has("damage")) {
                const godot::Array values = action["damage"];
                if (values.size() != 4)
                    throw std::runtime_error("Expected four damage values");
                for (int i = 0; i < 4; ++i)
                    car.damage[i] = number(values[i], 0, 1);
            }
            if (action.has("weapons")) {
                const godot::Array values = action["weapons"];
                if (values.size() != 3)
                    throw std::runtime_error("Expected three weapon slots");
                for (int i = 0; i < 3; ++i)
                    car.loadout.weapons[i] = string(values[i]);
            }
            refresh_visual(selected_);
            end_edit();
        } else
            return false;
        update_presentation();
        return true;
    } catch (const std::exception& error) {
        status_ = error.what();
        return false;
    }
}
} // namespace roadwars
