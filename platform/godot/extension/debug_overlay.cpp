#include "platform/godot/extension/debug_overlay.hpp"
#include "game_src/core/not_implemented.hpp"
#include "platform/godot/debug/responsive_window.hpp"
#include "platform/godot/extension/frame_trace.hpp"
#include "platform/godot/rendering/entity_scene.hpp"
#include "platform/godot/rendering/godot_scene_presentation.hpp"
#include <algorithm>
#include <cstdio>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <imgui.h>

namespace roadwars {
void OverlayLogger::_log_message(const godot::String& message, bool error) {
    try {
        if (messages)
            messages->append(message.utf8().get_data(), error);
    } catch (...) {
    }
}
void OverlayLogger::_log_error(
    const godot::String& function, const godot::String& file, int32_t line,
    const godot::String& code, const godot::String& rationale, bool, int32_t,
    const godot::TypedArray<godot::Ref<godot::ScriptBacktrace>>& backtraces) {
    try {
        auto text = std::string(code.utf8().get_data()) + " " + rationale.utf8().get_data() +
                    "\n  at " + file.utf8().get_data() + ":" + std::to_string(line) + " (" +
                    function.utf8().get_data() + ")";
        for (int64_t index = 0; index < backtraces.size(); ++index) {
            const godot::Ref<godot::ScriptBacktrace> trace = backtraces[index];
            if (trace.is_valid())
                text += "\n" + std::string(trace->format().utf8().get_data());
        }
        if (messages)
            messages->append(text, true);
    } catch (...) {
    }
}
namespace {
std::atomic<std::shared_ptr<extensions::DebugMessages>> diagnostic_messages;
void capture_diagnostic(const char* message) noexcept {
    try {
        if (const auto messages = diagnostic_messages.load())
            messages->append(message, true);
    } catch (...) {
    }
}
ImGuiKey imgui_key(godot::Key key) {
    const auto value = static_cast<int>(key);
    if (value >= godot::KEY_A && value <= godot::KEY_Z)
        return static_cast<ImGuiKey>(ImGuiKey_A + value - godot::KEY_A);
    if (value >= godot::KEY_0 && value <= godot::KEY_9)
        return static_cast<ImGuiKey>(ImGuiKey_0 + value - godot::KEY_0);
    switch (key) {
    case godot::KEY_TAB:
        return ImGuiKey_Tab;
    case godot::KEY_LEFT:
        return ImGuiKey_LeftArrow;
    case godot::KEY_RIGHT:
        return ImGuiKey_RightArrow;
    case godot::KEY_UP:
        return ImGuiKey_UpArrow;
    case godot::KEY_DOWN:
        return ImGuiKey_DownArrow;
    case godot::KEY_PAGEUP:
        return ImGuiKey_PageUp;
    case godot::KEY_PAGEDOWN:
        return ImGuiKey_PageDown;
    case godot::KEY_HOME:
        return ImGuiKey_Home;
    case godot::KEY_END:
        return ImGuiKey_End;
    case godot::KEY_INSERT:
        return ImGuiKey_Insert;
    case godot::KEY_DELETE:
        return ImGuiKey_Delete;
    case godot::KEY_BACKSPACE:
        return ImGuiKey_Backspace;
    case godot::KEY_SPACE:
        return ImGuiKey_Space;
    case godot::KEY_ENTER:
    case godot::KEY_KP_ENTER:
        return ImGuiKey_Enter;
    case godot::KEY_ESCAPE:
        return ImGuiKey_Escape;
    default:
        return ImGuiKey_None;
    }
}
} // namespace
DebugOverlayAdapter::DebugOverlayAdapter(godot::Node& host)
    : viewport_(host.get_viewport()), messages_(std::make_shared<extensions::DebugMessages>()) {
    logger_.instantiate();
    logger_->messages = messages_;
    godot::OS::get_singleton()->add_logger(logger_);
    streams_ = std::make_unique<extensions::ConsoleStreams>(messages_);
    std::vector<unsigned char> font;
    const auto path = godot::OS::get_singleton()->get_system_font_path("Consolas");
    if (!path.is_empty()) {
        const auto bytes = godot::FileAccess::get_file_as_bytes(path);
        if (bytes.size())
            font.assign(bytes.ptr(), bytes.ptr() + bytes.size());
    }
    ui_ = std::make_unique<extensions::DebugOverlay>(messages_, std::move(font));
    diagnostic_messages.store(messages_);
    diagnostic_handler.store(capture_diagnostic);
    layer_ = GodotEntityScene::attach<godot::CanvasLayer>(host, "DebugOverlay");
    layer_->set_layer(1000);
}
DebugOverlayAdapter::~DebugOverlayAdapter() {
    diagnostic_handler.store(nullptr);
    diagnostic_messages.store(nullptr);
    godot::OS::get_singleton()->remove_logger(logger_);
    streams_.reset();
    memdelete(layer_);

}
void DebugOverlayAdapter::frame(double delta, bool interactive, GodotScenePresentation* renderer) {
    const auto now = godot::Time::get_singleton()->get_ticks_usec();
    const auto frame = godot::Engine::get_singleton()->get_process_frames();
    // Normal play and externally stepped races both draw here. Count each engine frame once.
    if (frame != timing_frame_) {
        if (timing_usec_ && now > timing_usec_)
            ui_->record_frame_interval(static_cast<float>(now - timing_usec_) / 1000.0f);
        timing_usec_ = now;
        timing_frame_ = frame;
    }
    auto* display = godot::DisplayServer::get_singleton();
    const int screen = display->window_get_current_screen();
    if (!display_poll_usec_ || now - display_poll_usec_ >= 1000000) {
        FrameStageTimer timer(FrameStage::display_poll);
        float refresh = 0;
        std::string vsync = "Unavailable (headless)";
        if (display->get_name() != "headless") {
            refresh = display->screen_get_refresh_rate(screen);
            switch (display->window_get_vsync_mode()) {
            case godot::DisplayServer::VSYNC_DISABLED: vsync = "Disabled"; break;
            case godot::DisplayServer::VSYNC_ENABLED: vsync = "Enabled"; break;
            case godot::DisplayServer::VSYNC_ADAPTIVE: vsync = "Adaptive"; break;
            case godot::DisplayServer::VSYNC_MAILBOX: vsync = "Mailbox"; break;
            default: vsync = "Unknown"; break;
            }
        }
        ui_->set_display_timing(refresh, std::move(vsync));
        display_poll_usec_ = now;
    }
    float dpi;
    {
        FrameStageTimer timer(FrameStage::dpi_poll);
        dpi = std::max(static_cast<float>(display->screen_get_scale(screen)),
                       display->screen_get_dpi(screen) / 96.0f);
    }
    auto server = godot::RenderingServer::get_singleton();
    triangles_ = static_cast<std::uint64_t>(
        std::max(0, server->viewport_get_render_info(
                        viewport_->get_viewport_rid(),
                        godot::RenderingServer::VIEWPORT_RENDER_INFO_TYPE_VISIBLE,
                        godot::RenderingServer::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME)));
    const auto size = viewport_->get_visible_rect().size;
    auto data = ui_->frame(size.x, size.y, static_cast<float>(delta), dpi, triangles_, interactive,
                           renderer ? &renderer->classic_controls() : nullptr,
                           [this] {
                               if (extra_windows) extra_windows();
                               else draw_material_lab();
                           });
    if (renderer) renderer->sync_classic_controls();
    render(data);
}
void DebugOverlayAdapter::draw_material_lab() {
    auto* lab = layer_->get_parent()->get_node_or_null(godot::NodePath("Presentation/MaterialLab"));
    if (!lab) {
        material_preview_.unref();
        ui_->request_material_lab = false;
        return;
    }
    if (ui_->request_material_lab) {
        lab->call("open_lab");
        ui_->request_material_lab = false;
    }
    godot::Object* object = lab->get("panel");
    auto* panel = godot::Object::cast_to<godot::Node>(object);
    if (!panel) {
        material_preview_.unref();
        return;
    }
    const godot::Dictionary state = panel->call("debug_state");
    const godot::Dictionary values = state["values"];
    material_preview_ = state["preview"];
    const float scale = ui_->scale();
    const auto display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowSize(ImVec2(std::min(740 * scale, display.x - 24 * scale),
                                  std::min(640 * scale, display.y - 24 * scale)),
                            ImGuiCond_FirstUseEver);
    bool open = true;
    if (extensions::begin_debug_window("RoadWars Material Lab", &open,
                                       ImGuiWindowFlags_NoSavedSettings)) {
        if (material_preview_.is_valid()) {
            const float width = std::min(ImGui::GetContentRegionAvail().x, 620 * scale);
            ImGui::Image(reinterpret_cast<ImTextureID>(2), ImVec2(width, width / 3.1f));
        }
        const auto dropdown = [&](const char* label, const char* selected,
                                  const godot::Array& choices, const char* action) {
            const auto current = godot::String(selected).utf8();
            if (ImGui::BeginCombo(label, current.get_data())) {
                for (int64_t i = 0; i < choices.size(); ++i) {
                    const godot::String choice = choices[i];
                    if (ImGui::Selectable(choice.utf8().get_data(), choice == selected))
                        panel->call(action, choice);
                }
                ImGui::EndCombo();
            }
        };
        const godot::String selected = state["selected"];
        const godot::String kind = values.get("kind", "unknown");
        const godot::String source = values.get("source", "Flat");
        const godot::String coordinates = values.get("projection", "World XZ");
        dropdown("Original texture", selected.utf8().get_data(), state["ids"], "select_surface");
        dropdown("Material type", kind.utf8().get_data(), state["types"], "change_type");
        dropdown("Compare / normal source", source.utf8().get_data(), state["modes"], "change_source");
        if (ImGui::BeginCombo("Coordinates", coordinates.utf8().get_data())) {
            for (const char* option : {"World XZ", "UV"})
                if (ImGui::Selectable(option, coordinates == option))
                    panel->call("edit_value", "projection", option);
            ImGui::EndCombo();
        }
        const auto number = [&](const char* label, const char* key, float low, float high) {
            float value = values.get(key, low);
            if (ImGui::SliderFloat(label, &value, low, high, "%.3f"))
                panel->call("edit_value", key, value);
        };
        number("Normal strength", "strength", 0, 2);
        number("Meso intensity", "meso", 0, 2);
        number("Micro intensity", "micro", 0, 2);
        number("Meso tiling multiplier", "meso_scale", .1f, 8);
        number("Micro tiling multiplier", "micro_scale", .1f, 8);
        number("Height amplitude (mm)", "height_mm", .01f, 30);
        const bool dry = state["dry"];
        number("Roughness", "roughness", dry ? .65f : .08f, 1);
        ImGui::BeginDisabled(dry);
        number("Metallic", "metallic", 0, 1);
        ImGui::EndDisabled();
        number("Dielectric specular", "specular", 0, .6f);
        number("Fade start (m)", "fade_start", 0, 250);
        number("Fade end (m)", "fade_end", .1f, 500);
        number("Specular anti-aliasing", "aa", 0, 1);
        bool rotate = state["rotate"];
        if (ImGui::Checkbox("Rotate preview light", &rotate))
            panel->set("rotate_light", rotate);
        ImGui::InputText("Normal PNG path", normal_path_.data(), normal_path_.size());
        if (ImGui::Button("Browse normal PNG...")) {
            normal_directory_ = godot::String::utf8(normal_path_.data()).get_base_dir();
            if (normal_directory_.is_empty())
                normal_directory_ = godot::OS::get_singleton()->get_system_dir(godot::OS::SYSTEM_DIR_DESKTOP);
            normal_browser_refresh_ = true;
            ImGui::OpenPopup("Choose normal PNG");
        }
        bool browse_open = true;
        ImGui::SetNextWindowSize(ImVec2(600 * scale, 430 * scale), ImGuiCond_FirstUseEver);
        if (ImGui::BeginPopupModal("Choose normal PNG", &browse_open)) {
            if (normal_browser_refresh_) {
                normal_folders_ = godot::DirAccess::get_directories_at(normal_directory_);
                normal_files_ = godot::DirAccess::get_files_at(normal_directory_);
                normal_browser_refresh_ = false;
            }
            ImGui::TextWrapped("%s", normal_directory_.utf8().get_data());
            if (ImGui::Button("Parent directory")) {
                normal_directory_ = normal_directory_.path_join("..").simplify_path();
                normal_browser_refresh_ = true;
            }
            ImGui::BeginChild("Files", ImVec2(0, 250 * scale), true);
            for (int64_t i = 0; i < normal_folders_.size(); ++i) {
                const auto folder = normal_folders_[i];
                const auto label = godot::String("[Directory] ") + folder;
                if (ImGui::Selectable(label.utf8().get_data())) {
                    normal_directory_ = normal_directory_.path_join(folder);
                    normal_browser_refresh_ = true;
                    break;
                }
            }
            for (int64_t i = 0; i < normal_files_.size(); ++i) {
                const auto file = normal_files_[i];
                if (file.to_lower().ends_with(".png") && ImGui::Selectable(file.utf8().get_data())) {
                    const auto path = normal_directory_.path_join(file).utf8();
                    const auto length = std::min<std::size_t>(path.length(), normal_path_.size() - 1);
                    std::copy_n(path.get_data(), length, normal_path_.data());
                    normal_path_[length] = 0;
                }
            }
            ImGui::EndChild();
            ImGui::InputText("Full path", normal_path_.data(), normal_path_.size());
            if (ImGui::Button("Load PNG")) {
                panel->call("import_normal_path", godot::String::utf8(normal_path_.data()));
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        if (ImGui::Button("Load authored or archived normal PNG"))
            panel->call("import_normal_path", godot::String::utf8(normal_path_.data()));
        if (ImGui::Button("Save approved profile for this texture"))
            panel->call("save_profile");
        const godot::String message = state["message"];
        ImGui::TextWrapped("%s", message.utf8().get_data());
    }
    ImGui::End();
    if (!open) {
        panel->call("close");
        material_preview_.unref();
    }
}
void DebugOverlayAdapter::render(ImDrawData* data) {
    auto* server = godot::RenderingServer::get_singleton();
    if (font_revision_ != ui_->font_revision()) {
        int width, height;
        const auto* pixels = ui_->font_pixels(width, height);
        godot::PackedByteArray bytes;
        bytes.resize(int64_t(width) * height * 4);
        std::copy_n(pixels, bytes.size(), bytes.ptrw());
        const auto image =
            godot::Image::create_from_data(width, height, false, godot::Image::FORMAT_RGBA8, bytes);
        font_ = godot::ImageTexture::create_from_image(image);
        font_revision_ = ui_->font_revision();
    }
    std::size_t used = 0;
    for (int list_index = 0; list_index < data->CmdListsCount; ++list_index) {
        const auto* list = data->CmdLists[list_index];
        // Convert each ImGui vertex list once, sharing its packed arrays across commands.
        godot::PackedVector2Array points, uvs;
        godot::PackedColorArray colors;
        points.resize(list->VtxBuffer.Size);
        uvs.resize(list->VtxBuffer.Size);
        colors.resize(list->VtxBuffer.Size);
        auto* point = points.ptrw();
        auto* uv = uvs.ptrw();
        auto* color = colors.ptrw();
        for (int i = 0; i < list->VtxBuffer.Size; ++i) {
            const auto& vertex = list->VtxBuffer[i];
            point[i] = {vertex.pos.x - data->DisplayPos.x, vertex.pos.y - data->DisplayPos.y};
            uv[i] = {vertex.uv.x, vertex.uv.y};
            color[i] = godot::Color((vertex.col & 255) / 255.f,
                                   ((vertex.col >> 8) & 255) / 255.f,
                                   ((vertex.col >> 16) & 255) / 255.f,
                                   ((vertex.col >> 24) & 255) / 255.f);
        }
        for (const auto& command : list->CmdBuffer) {
            if (command.UserCallback) {
                if (command.UserCallback != ImDrawCallback_ResetRenderState)
                    command.UserCallback(list, &command);
                continue;
            }
            if (!command.ElemCount)
                continue;
            const godot::Vector2 corner(command.ClipRect.x - data->DisplayPos.x,
                                         command.ClipRect.y - data->DisplayPos.y);
            const godot::Vector2 size(command.ClipRect.z - command.ClipRect.x,
                                     command.ClipRect.w - command.ClipRect.y);
            if (size.x <= 0 || size.y <= 0)
                continue;
            if (used == draw_items_.size()) {
                trace_resource(FrameResource::ui_item);
                auto* node = GodotEntityScene::attach<godot::Node2D>(
                    *layer_, "ImGuiCommand_" + godot::String::num_uint64(used));
                draw_items_.push_back({node, {}});
            }
            auto& item = draw_items_[used++];
            const auto canvas = item.node->get_canvas_item();
            server->canvas_item_clear(canvas);
            item.node->set_position(corner);
            item.node->show();
            // Node-owned canvas clipping replaces Control widgets entirely. This private
            // submission path is exclusive to ImGui diagnostics, never game UI or world geometry.
            server->canvas_item_set_custom_rect(canvas, true, godot::Rect2({}, size));
            server->canvas_item_set_clip(canvas, true);
            server->canvas_item_add_set_transform(canvas, godot::Transform2D(0, -corner));
            item.indices.resize(command.ElemCount);
            auto* indices = item.indices.ptrw();
            for (unsigned i = 0; i < command.ElemCount; ++i)
                indices[i] = list->IdxBuffer[command.IdxOffset + i] + command.VtxOffset;
            const auto texture = command.GetTexID() == reinterpret_cast<ImTextureID>(2) &&
                                         material_preview_.is_valid()
                                     ? material_preview_->get_rid() : font_->get_rid();
            server->canvas_item_add_triangle_array(canvas, item.indices, points, colors, uvs,
                                                  {}, {}, texture);
        }
    }
    for (; used < draw_items_.size(); ++used) {
        server->canvas_item_clear(draw_items_[used].node->get_canvas_item());
        draw_items_[used].node->hide();
    }
}
bool DebugOverlayAdapter::input(const godot::Ref<godot::InputEvent>& event, bool interactive) {
    if (!interactive)
        return false;
    const godot::Ref<godot::InputEventMouseMotion> motion = event;
    if (motion.is_valid()) {
        const auto p = motion->get_position();
        ui_->mouse_position(p.x, p.y);
        return ui_->hit_test(p.x, p.y);
    }
    const godot::Ref<godot::InputEventMouseButton> button = event;
    if (button.is_valid()) {
        const auto p = button->get_position();
        ui_->mouse_position(p.x, p.y);
        const auto index = button->get_button_index();
        if (index >= godot::MOUSE_BUTTON_WHEEL_UP && index <= godot::MOUSE_BUTTON_WHEEL_RIGHT) {
            if (button->is_pressed())
                ui_->mouse_wheel(index == godot::MOUSE_BUTTON_WHEEL_LEFT    ? 1
                                 : index == godot::MOUSE_BUTTON_WHEEL_RIGHT ? -1
                                                                            : 0,
                                 index == godot::MOUSE_BUTTON_WHEEL_UP     ? 1
                                 : index == godot::MOUSE_BUTTON_WHEEL_DOWN ? -1
                                                                           : 0);
        } else {
            const int mapped = index == godot::MOUSE_BUTTON_LEFT     ? 0
                               : index == godot::MOUSE_BUTTON_RIGHT  ? 1
                               : index == godot::MOUSE_BUTTON_MIDDLE ? 2
                                                                     : -1;
            if (mapped >= 0)
                ui_->mouse_button(mapped, button->is_pressed());
        }
        return ui_->hit_test(p.x, p.y);
    }
    const godot::Ref<godot::InputEventKey> key = event;
    if (key.is_valid()) {
        ui_->key(ImGuiMod_Ctrl, key->is_ctrl_pressed());
        ui_->key(ImGuiMod_Shift, key->is_shift_pressed());
        ui_->key(ImGuiMod_Alt, key->is_alt_pressed());
        ui_->key(ImGuiMod_Super, key->is_meta_pressed());
        ui_->key(imgui_key(key->get_keycode()), key->is_pressed());
        if (key->is_pressed() && !key->is_ctrl_pressed() && !key->is_meta_pressed())
            ui_->text(key->get_unicode());
        return true;
    }
    return false;
}
void DebugOverlayAdapter::focus(bool focused) { ui_->focus(focused); }
void DebugOverlayAdapter::show_error(const char* message) {
    messages_->append(message, true);
    ui_->set_collapsed(false);
}
int DebugOverlayAdapter::live_rids() const {
    return 1 + (font_.is_valid() ? 1 : 0) + static_cast<int>(draw_items_.size() * 2);
}
} // namespace roadwars
