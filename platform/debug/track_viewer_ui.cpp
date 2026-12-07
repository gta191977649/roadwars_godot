#include "game_src/unresolved/contact_orientation.hpp"
#include "platform/debug/track_viewer.hpp"
#include "platform/godot/debug/responsive_window.hpp"
#include "platform/godot/extension/debug_overlay.hpp"
#include "platform/godot/extension/graphics_settings_adapter.hpp"
#include "platform/godot/rendering/godot_scene_presentation.hpp"
#include <algorithm>
#include <cmath>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <imgui.h>
#include <stdexcept>
#include <utility>

namespace roadwars {
namespace {
godot::Vector3 reflected(Vec3 p) { return {p.x, p.y, -p.z}; }
Vec3 transformed(const Transform& t, Vec3 p) {
    return {t.origin.x + t.basis[0].x * p.x + t.basis[1].x * p.y + t.basis[2].x * p.z,
            t.origin.y + t.basis[0].y * p.x + t.basis[1].y * p.y + t.basis[2].y * p.z,
            t.origin.z + t.basis[0].z * p.x + t.basis[1].z * p.y + t.basis[2].z * p.z};
}
void hint(const char* value) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        ImGui::SetTooltip("%s", value);
}
bool matches(const std::string& value, const char* filter) {
    if (!*filter)
        return true;
    return godot::String(value.c_str()).to_lower().contains(godot::String(filter).to_lower());
}
float distance_to_segment(godot::Vector2 p, godot::Vector2 a, godot::Vector2 b) {
    const auto edge = b - a;
    const auto t = edge.length_squared() > 0
                       ? std::clamp((p - a).dot(edge) / edge.length_squared(), 0.f, 1.f)
                       : 0.f;
    return p.distance_to(a + edge * t);
}
std::vector<godot::Vector3> axis_points(Vec3 center, int axis, float size, bool rotate) {
    std::vector<godot::Vector3> points;
    const auto origin = reflected(center);
    if (!rotate) {
        points.push_back(origin);
        godot::Vector3 direction;
        direction[axis] = axis == 2 ? -size : size;
        points.push_back(origin + direction);
    } else {
        for (int n = 0; n <= 64; ++n) {
            godot::Vector3 offset;
            offset[(axis + 1) % 3] = std::cos(n * 6.28318530718f / 64) * size;
            offset[(axis + 2) % 3] = std::sin(n * 6.28318530718f / 64) * size;
            points.push_back(origin + offset);
        }
    }
    return points;
}
} // namespace

int TrackViewerController::hit_gizmo(godot::Vector2 mouse) const {
    if (selected_ < 0)
        return -1;
    auto* camera =
        godot::Object::cast_to<godot::Camera3D>(host_.get_node_or_null("Presentation/Camera"));
    if (!camera)
        return -1;
    const auto center = document_.vehicles[selected_].position;
    const auto size =
        std::clamp(camera->get_global_position().distance_to(reflected(center)) * .12f, 1.5f, 20.f);
    float nearest = 9 * overlay_.ui().scale();
    int selected = -1;
    for (int axis = 0; axis < 3; ++axis) {
        const auto points = axis_points(center, axis, size, rotate_tool_);
        for (std::size_t n = 1; n < points.size(); ++n) {
            if (camera->is_position_behind(points[n - 1]) || camera->is_position_behind(points[n]))
                continue;
            const auto distance =
                distance_to_segment(mouse, camera->unproject_position(points[n - 1]),
                                    camera->unproject_position(points[n]));
            if (distance < nearest) {
                nearest = distance;
                selected = axis;
            }
        }
    }
    return selected;
}
void TrackViewerController::draw_gizmo() {
    if (selected_ < 0 || flying_ || !document_.vehicles[selected_].visible)
        return;
    auto* camera =
        godot::Object::cast_to<godot::Camera3D>(host_.get_node_or_null("Presentation/Camera"));
    if (!camera)
        return;
    const auto& car = document_.vehicles[selected_];
    const auto transform =
        original_vehicle_transform(car.position, car.angles.x, car.angles.y, car.angles.z);
    const auto& bounds = visuals_[selected_].bounds;
    std::array<godot::Vector3, 8> corners;
    for (int i = 0; i < 8; ++i)
        corners[i] = reflected(transformed(transform, {i & 1 ? bounds[0].x : bounds[1].x,
                                                       i & 2 ? bounds[0].y : bounds[1].y,
                                                       i & 4 ? bounds[0].z : bounds[1].z}));
    auto* draw = ImGui::GetBackgroundDrawList();
    const auto im = [](godot::Vector2 p) { return ImVec2(p.x, p.y); };
    for (int i = 0; i < 8; ++i)
        for (int axis = 0; axis < 3; ++axis) {
            const auto j = i ^ (1 << axis);
            if (j <= i || camera->is_position_behind(corners[i]) ||
                camera->is_position_behind(corners[j]))
                continue;
            draw->AddLine(im(camera->unproject_position(corners[i])),
                          im(camera->unproject_position(corners[j])), IM_COL32(255, 205, 80, 210),
                          1.3f);
        }
    constexpr std::array<ImU32, 3> colours{
        {IM_COL32(245, 85, 85, 255), IM_COL32(95, 225, 110, 255), IM_COL32(90, 155, 255, 255)}};
    const auto size = std::clamp(
        camera->get_global_position().distance_to(reflected(car.position)) * .12f, 1.5f, 20.f);
    for (int axis = 0; axis < 3; ++axis) {
        const auto points = axis_points(car.position, axis, size, rotate_tool_);
        for (std::size_t n = 1; n < points.size(); ++n) {
            if (camera->is_position_behind(points[n - 1]) || camera->is_position_behind(points[n]))
                continue;
            draw->AddLine(im(camera->unproject_position(points[n - 1])),
                          im(camera->unproject_position(points[n])), colours[axis],
                          selected_axis_ == axis && dragging_ ? 5.f : 3.f);
        }
        if (!rotate_tool_ && !camera->is_position_behind(points.back())) {
            const auto end = im(camera->unproject_position(points.back()));
            draw->AddCircleFilled(end, 5, colours[axis]);
            draw->AddText(ImVec2(end.x + 7, end.y), colours[axis],
                          axis == 0   ? "X"
                          : axis == 1 ? "Y"
                                      : "Z");
        }
    }
}
void TrackViewerController::draw_ui() {
    const float scale = overlay_.ui().scale();
    const auto screen = ImGui::GetIO().DisplaySize;
    const auto safely = [&](const auto& operation) {
        try {
            operation();
        } catch (const std::exception& error) {
            status_ = error.what();
            edit_before_.clear();
        }
    };
    const auto record = [&](const char* name) {
        const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        godot::Array position;
        position.push_back((a.x + b.x) * .5f);
        position.push_back((a.y + b.y) * .5f);
        ui_positions_[name] = position;
    };
    const auto tab = [&](const char* name, const char* identity, ImGuiTabItemFlags flags = 0) {
        const bool active = ImGui::BeginTabItem(name, nullptr, flags);
        record(identity);
        return active;
    };
    const auto label = [](const char* name) {
        ImGui::TextUnformatted(name);
        ImGui::SetNextItemWidth(-1);
    };
    draw_gizmo();
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
    ImGui::SetNextWindowSize(screen, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(.035f, .047f, .065f, .97f));
    ImGui::Begin("Trackviewer workspace", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_MenuBar);
    if (ImGui::BeginMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Save layout", "Ctrl+S"))
                save();
            if (ImGui::MenuItem("Save as / Open layout", "Ctrl+O"))
                show_files_ = true;
            ImGui::Separator();
            if (ImGui::MenuItem("Open screenshots folder"))
                godot::OS::get_singleton()->shell_open(
                    godot::ProjectSettings::get_singleton()->globalize_path(
                        "user://trackviewer/screenshots"));
            if (ImGui::MenuItem("Return to main menu", "Esc"))
                request(Pending::exit);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit")) {
            if (ImGui::MenuItem("Undo", "Ctrl+Z", false, !undo_.empty()))
                safely([&] { undo(false); });
            if (ImGui::MenuItem("Redo", "Ctrl+Y", false, !redo_.empty()))
                safely([&] { undo(true); });
            ImGui::Separator();
            if (ImGui::MenuItem("Duplicate vehicle", "Ctrl+D", false, selected_ >= 0))
                safely([&] { duplicate_selected(); });
            if (ImGui::MenuItem("Delete vehicle", "Del", false, selected_ >= 0))
                delete_selected();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View")) {
            if (ImGui::MenuItem("Clean view", "Tab"))
                hidden_ = true;
            if (ImGui::MenuItem("Focus vehicle", "F"))
                focus_selected();
            if (ImGui::MenuItem("Console", "F8")) {
                overlay_.ui().show_console = !overlay_.ui().show_console;
                overlay_.ui().set_collapsed(false);
            }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Help")) {
            ImGui::TextUnformatted("Hold RMB: mouse look + WASD flight");
            ImGui::TextUnformatted("Q / E: down / up   |   Shift / Ctrl: fast / slow");
            ImGui::TextUnformatted("Wheel: FOV or speed (choose in Camera)");
            ImGui::TextUnformatted("Shift + wheel: temporarily adjust the other setting");
            ImGui::TextUnformatted("T / R: move / rotate   |   F: focus selection");
            ImGui::TextUnformatted("P: Original / Enhanced   |   Tab: hide all UI");
            ImGui::TextUnformatted("F12: screenshot   |   Shift+F12: matched comparison");
            ImGui::EndMenu();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("  TRACKVIEWER  /  %s%s", document_.track.c_str(), dirty_ ? " *" : "");
        ImGui::EndMenuBar();
    }
    ImGui::BeginChild("Pipeline and capture", ImVec2(0, 58 * scale), true,
                      ImGuiWindowFlags_HorizontalScrollbar);
    if (ImGui::RadioButton("Original", !enhanced()))
        switch_pipeline(false);
    record("original");
    ImGui::SameLine();
    if (ImGui::RadioButton("Enhanced", enhanced()))
        switch_pipeline(true);
    record("enhanced");
    hint("P: switch pipeline. Camera, vehicles and scene time stay fixed.");
    ImGui::SameLine(0, 24 * scale);
    if (ImGui::Button("Snapshot"))
        begin_capture(false);
    record("snapshot");
    hint("F12: save a clean PNG at the current viewport resolution.");
    ImGui::SameLine();
    if (ImGui::Button("Compare pair"))
        begin_capture(true);
    record("compare");
    hint("Shift+F12: matched Original / Enhanced PNGs, comparison sheet and metadata.");
    ImGui::SameLine(0, 20 * scale);
    ImGui::TextDisabled("FOV %.0f  |  Wheel: %s", document_.fov,
                        wheel_mode_ == 0 ? "FOV" : "speed");
    ImGui::EndChild();

    const bool narrow = screen.x < 960 * scale;
    if (narrow) {
        for (int panel = 0; panel < 3; ++panel) {
            if (panel)
                ImGui::SameLine();
            const char* names[] = {"View", "Library", "Inspector"};
            if (ImGui::RadioButton(names[panel], narrow_panel_ == panel))
                narrow_panel_ = panel;
            record(names[panel]);
        }
    }
    if (narrow && show_files_)
        narrow_panel_ = 1;
    if (narrow && narrow_panel_ != 0)
        overlay_.ui().world_input_rect.reset();
    const float workspace_height = std::max(1.f, ImGui::GetContentRegionAvail().y - 52 * scale);
    const bool open_layouts = std::exchange(show_files_, false);
    if (ImGui::BeginTable(narrow ? "Narrow workspace layout" : "Workspace layout", narrow ? 1 : 3,
                          ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp |
                              ImGuiTableFlags_BordersInnerV,
                          ImVec2(0, workspace_height))) {
        if (!narrow) {
            ImGui::TableSetupColumn("Library", ImGuiTableColumnFlags_WidthFixed, 245 * scale);
            ImGui::TableSetupColumn("View", ImGuiTableColumnFlags_WidthStretch, 1);
            ImGui::TableSetupColumn("Inspector", ImGuiTableColumnFlags_WidthFixed, 310 * scale);
        } else
            ImGui::TableSetupColumn("Panel", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableNextRow();
        if (!narrow || narrow_panel_ == 1) {
            ImGui::TableSetColumnIndex(0);
            ImGui::BeginChild("Library", ImVec2(0, workspace_height - 8 * scale), true);
            if (ImGui::BeginTabBar("Library categories")) {
                if (ImGui::BeginTabItem("Scene")) {
                    label("Track library");
                    ImGui::InputTextWithHint("##track_filter", "Search tracks...",
                                             track_filter_.data(), track_filter_.size());
                    ImGui::Spacing();
                    for (const auto& track : tracks_)
                        if (matches(track, track_filter_.data()) &&
                            ImGui::Selectable(track.c_str(), track == document_.track))
                            request(Pending::track, track);
                    ImGui::Separator();
                    ImGui::TextWrapped(
                        "Switching tracks starts a new layout. Save your current work first.");
                    ImGui::EndTabItem();
                }
                if (tab("Vehicles", "library_vehicles")) {
                    if (ImGui::CollapsingHeader("Add a vehicle", ImGuiTreeNodeFlags_DefaultOpen)) {
                        ImGui::SetNextItemWidth(-1);
                        ImGui::InputTextWithHint("##car_filter", "Search models...",
                                                 car_filter_.data(), car_filter_.size());
                        ImGui::SetNextItemWidth(-1);
                        if (ImGui::BeginCombo("##add_model", "Choose a model to add...")) {
                            for (const auto& model : cars_)
                                if (matches(model, car_filter_.data()) &&
                                    ImGui::Selectable(model.c_str()))
                                    safely([&] { add_vehicle(model); });
                            ImGui::EndCombo();
                        }
                    }
                    ImGui::SeparatorText("Placed vehicles");
                    for (std::size_t i = 0; i < document_.vehicles.size(); ++i) {
                        const auto& car = document_.vehicles[i];
                        ImGui::PushID(int(car.id));
                        const auto name = car.model + " #" + std::to_string(car.id) +
                                          (car.visible ? "" : " (hidden)");
                        if (ImGui::Selectable(name.c_str(), selected_ == int(i)))
                            selected_ = int(i);
                        ImGui::PopID();
                    }
                    if (document_.vehicles.empty())
                        ImGui::TextWrapped("Add a model above to begin arranging your shot.");
                    ImGui::Separator();
                    ImGui::BeginDisabled(selected_ < 0);
                    if (ImGui::Button("Duplicate"))
                        safely([&] { duplicate_selected(); });
                    ImGui::SameLine();
                    if (ImGui::Button("Delete"))
                        delete_selected();
                    if (ImGui::Button("Focus selected [F]", ImVec2(-1, 0)))
                        focus_selected();
                    ImGui::EndDisabled();
                    ImGui::EndTabItem();
                }
                if (tab("Layouts", "library_layouts",
                        open_layouts ? ImGuiTabItemFlags_SetSelected : 0)) {
                    label("Layout name");
                    ImGui::InputText("##layout_name", layout_name_.data(), layout_name_.size());
                    if (ImGui::Button("Save / Save as", ImVec2(-1, 0)))
                        save();
                    record("save");
                    ImGui::SeparatorText("Saved layouts");
                    if (ImGui::Button("Refresh list"))
                        refresh_layouts();
                    for (const auto& layout : layouts_)
                        if (ImGui::Selectable(layout.c_str()))
                            request(Pending::load, layout);
                    ImGui::Spacing();
                    ImGui::TextWrapped(
                        "Saves the scene, vehicles, equipment, damage, camera, FOV and "
                        "rendering profile.");
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
            ImGui::EndChild();
        }
        if (!narrow || narrow_panel_ == 0) {
            ImGui::TableSetColumnIndex(narrow ? 0 : 1);
            const auto view_min = ImGui::GetCursorScreenPos();
            const auto view_size = ImGui::GetContentRegionAvail();
            const ImVec2 view_max(view_min.x + view_size.x,
                                  view_min.y + workspace_height - 8 * scale);
            overlay_.ui().world_input_rect =
                std::array<float, 4>{view_min.x, view_min.y, view_max.x, view_max.y};
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRect(view_min, view_max, IM_COL32(125, 145, 170, 100));
            draw->AddText(ImVec2(view_min.x + 10 * scale, view_max.y - 28 * scale),
                          IM_COL32(230, 235, 245, 220), "RMB: fly   |   Tab: clean view");
            ImGui::Dummy(ImVec2(0, workspace_height - 8 * scale));
        }
        if (!narrow || narrow_panel_ == 2) {
            ImGui::TableSetColumnIndex(narrow ? 0 : 2);
            ImGui::BeginChild("Inspector", ImVec2(0, workspace_height - 8 * scale), true);
            if (ImGui::BeginTabBar("Inspector categories")) {
                const auto before = serialize();
                bool appearance_changed = false;
                const auto edited = [&] {
                    if (ImGui::IsItemActivated() && edit_before_.is_empty())
                        edit_before_ = before;
                    if (ImGui::IsItemDeactivatedAfterEdit())
                        end_edit();
                };
                if (tab("Transform", "inspector_transform")) {
                    if (selected_ < 0)
                        ImGui::TextWrapped(
                            "Select a vehicle in the world or in Library > Vehicles.");
                    else {
                        auto& car = document_.vehicles.at(selected_);
                        ImGui::Text("%s #%llu", car.model.c_str(),
                                    static_cast<unsigned long long>(car.id));
                        ImGui::Separator();
                        if (ImGui::RadioButton("Move [T]", !rotate_tool_))
                            rotate_tool_ = false;
                        ImGui::SameLine();
                        if (ImGui::RadioButton("Rotate [R]", rotate_tool_))
                            rotate_tool_ = true;
                        label("Position (X / Y / Z)");
                        float values[]{car.position.x, car.position.y, car.position.z};
                        if (ImGui::DragFloat3("##position", values, .05f))
                            car.position = {values[0], values[1], values[2]};
                        edited();
                        label("Rotation (yaw / pitch / roll)");
                        float angles[]{car.angles.x, car.angles.y, car.angles.z};
                        if (ImGui::DragFloat3("##angles", angles, .5f))
                            car.angles = {angles[0], angles[1], angles[2]};
                        edited();
                        ImGui::Spacing();
                        if (ImGui::Checkbox("Visible", &car.visible))
                            remember(before);
                        ImGui::Checkbox("Snap to ground while dragging", &snap_);
                        if (ImGui::Button("Place on ground", ImVec2(-1, 0))) {
                            begin_edit();
                            ground_vehicle(selected_);
                            end_edit();
                        }
                        if (ImGui::Button("Reset vehicle pose", ImVec2(-1, 0))) {
                            begin_edit();
                            car.position = world_->collision().spawn().position;
                            car.angles = {world_->collision().spawn().heading_degrees, 0, 0};
                            ground_vehicle(selected_);
                            end_edit();
                        }
                        if (ImGui::Button("Focus camera [F]", ImVec2(-1, 0)))
                            focus_selected();
                        ImGui::Spacing();
                        ImGui::TextWrapped(
                            "Drag the vehicle to move across the ground. Use coloured "
                            "handles to constrain an axis.");
                    }
                    ImGui::EndTabItem();
                }
                if (tab("Vehicle", "inspector_vehicle")) {
                    if (selected_ < 0)
                        ImGui::TextWrapped("Select a vehicle to edit its appearance.");
                    else if (ImGui::BeginTabBar("Vehicle categories")) {
                        auto& car = document_.vehicles.at(selected_);
                        if (ImGui::BeginTabItem("Equipment")) {
                            label("Model");
                            if (ImGui::BeginCombo("##model", car.model.c_str())) {
                                for (const auto& model : cars_)
                                    if (ImGui::Selectable(model.c_str(), model == car.model)) {
                                        begin_edit();
                                        car.model = model;
                                        appearance_changed = true;
                                    }
                                ImGui::EndCombo();
                            }
                            label("Paint job (0 = stock)");
                            appearance_changed |=
                                ImGui::SliderInt("##paint", &car.loadout.paint_job, 0, 6);
                            edited();
                            label("Tire type");
                            if (ImGui::BeginCombo("##tires", car.loadout.tires.type.c_str())) {
                                for (const auto& type : tire_types_)
                                    if (ImGui::Selectable(type.c_str(),
                                                          type == car.loadout.tires.type)) {
                                        begin_edit();
                                        car.loadout.tires.type = type;
                                        car.loadout.tires.quality = "Poor";
                                        appearance_changed = true;
                                    }
                                ImGui::EndCombo();
                            }
                            Configuration config;
                            float count{};
                            tire_qualities_.clear();
                            if (config.load(resources_, "Cars/Shared/Tires/" +
                                                            car.loadout.tires.type + "/Data.ini") ==
                                    Result::ok &&
                                config.number("ORDERING", "NUMITEMS", count) == Result::ok &&
                                count > 0 && count <= 256)
                                for (int i = 0; i < int(count); ++i)
                                    tire_qualities_.push_back(
                                        config.value("ORDERING", "ITEM" + std::to_string(i)));
                            label("Tire quality");
                            if (ImGui::BeginCombo("##quality", car.loadout.tires.quality.c_str())) {
                                for (const auto& quality : tire_qualities_)
                                    if (ImGui::Selectable(quality.c_str(),
                                                          quality == car.loadout.tires.quality)) {
                                        begin_edit();
                                        car.loadout.tires.quality = quality;
                                        appearance_changed = true;
                                    }
                                ImGui::EndCombo();
                            }
                            ImGui::SeparatorText("Mounted weapons");
                            constexpr const char* slots[]{"Front", "Side", "Rear"};
                            for (int slot = 0; slot < 3; ++slot) {
                                ImGui::PushID(slot);
                                label(slots[slot]);
                                auto& selection = car.loadout.weapons[slot];
                                if (ImGui::BeginCombo("##weapon", selection.empty()
                                                                      ? "(none)"
                                                                      : selection.c_str())) {
                                    if (ImGui::Selectable("(none)", selection.empty())) {
                                        begin_edit();
                                        selection.clear();
                                        appearance_changed = true;
                                    }
                                    for (const auto& weapon : weapon_descriptors())
                                        if (int(weapon.slot) == slot &&
                                            ImGui::Selectable(weapon.name.data(),
                                                              selection == weapon.name)) {
                                            begin_edit();
                                            selection = weapon.name;
                                            appearance_changed = true;
                                        }
                                    ImGui::EndCombo();
                                }
                                ImGui::PopID();
                            }
                            ImGui::TextDisabled("Display pose; no weapon firing.");
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Damage")) {
                            constexpr const char* sides[]{"Front", "Right", "Rear", "Left"};
                            for (int side = 0; side < 4; ++side) {
                                ImGui::PushID(side);
                                label(sides[side]);
                                appearance_changed |=
                                    ImGui::SliderFloat("##damage", &car.damage[side], 0, 1, "%.2f");
                                edited();
                                ImGui::PopID();
                            }
                            if (ImGui::Button("Repair all damage", ImVec2(-1, 0))) {
                                begin_edit();
                                car.damage = {};
                                appearance_changed = true;
                            }
                            ImGui::TextWrapped(
                                "Artistic damage uses the existing body deformation and "
                                "paint damage operations. Each vehicle is independent.");
                            ImGui::EndTabItem();
                        }
                        ImGui::EndTabBar();
                    }
                    ImGui::EndTabItem();
                }
                if (tab("Camera", "inspector_camera")) {
                    ImGui::SeparatorText("Lens and framing");
                    label("Field of view");
                    ImGui::SliderFloat("##fov", &document_.fov, 15, 120, "%.0f degrees");
                    record("fov");
                    constexpr float presets[]{35, 50, 60, 75, 90};
                    for (int i = 0; i < 5; ++i) {
                        if (i)
                            ImGui::SameLine();
                        const auto name = std::to_string(int(presets[i]));
                        if (ImGui::Button(name.c_str()))
                            document_.fov = presets[i];
                    }
                    label("Mouse wheel adjusts");
                    ImGui::RadioButton("FOV (zoom)", &wheel_mode_, 0);
                    record("wheel_mode");
                    ImGui::SameLine();
                    ImGui::RadioButton("Move speed", &wheel_mode_, 1);
                    record("wheel_speed");
                    ImGui::TextWrapped(
                        "Wheel up zooms in. Hold Shift to temporarily adjust the other "
                        "setting. Scroll over panels to scroll the UI.");
                    ImGui::SeparatorText("Free flight");
                    label("Move speed");
                    ImGui::SliderFloat("##speed", &speed_, .1f, 500, "%.1f",
                                       ImGuiSliderFlags_Logarithmic);
                    label("Mouse sensitivity");
                    ImGui::SliderFloat("##sensitivity", &sensitivity_, .02f, .5f, "%.2f");
                    if (ImGui::Button("Focus selected / Reset camera", ImVec2(-1, 0)))
                        focus_selected();
                    ImGui::Spacing();
                    ImGui::TextWrapped(
                        "Hold RMB and use WASD. Q/E moves down/up. Shift accelerates; "
                        "Ctrl slows down.");
                    ImGui::EndTabItem();
                }
                if (tab("Render", "inspector_render")) {
                    draw_graphics_controls();
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
                if (appearance_changed && selected_ >= 0) {
                    try {
                        refresh_visual(selected_);
                        if (!ImGui::IsAnyItemActive())
                            end_edit();
                    } catch (const std::exception& error) {
                        const std::string message = error.what();
                        edit_before_.clear();
                        restore(before);
                        status_ = message + " Previous appearance restored.";
                    }
                }
            }
            ImGui::EndChild();
        }
        ImGui::EndTable();
    }
    ImGui::BeginChild("Status", ImVec2(0, 0), true,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::TextWrapped("%s", status_.c_str());
    ImGui::EndChild();
    if (pending_ != Pending::none && dirty_)
        ImGui::OpenPopup("Unsaved layout");
    extensions::constrain_debug_window("Unsaved layout");
    if (ImGui::BeginPopupModal("Unsaved layout", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Save this layout before continuing?");
        label("Layout name");
        ImGui::InputText("##pending_name", layout_name_.data(), layout_name_.size());
        if (ImGui::Button("Save and continue") && save())
            ImGui::CloseCurrentPopup();
        record("confirm_save");
        ImGui::SameLine();
        if (ImGui::Button("Discard")) {
            saved_ = serialize();
            dirty_ = false;
            ImGui::CloseCurrentPopup();
        }
        record("confirm_discard");
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            pending_ = Pending::none;
            ImGui::CloseCurrentPopup();
        }
        record("confirm_cancel");
        ImGui::EndPopup();
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}
} // namespace roadwars
