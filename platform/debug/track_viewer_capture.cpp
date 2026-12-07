#include "platform/debug/track_viewer.hpp"
#include "platform/godot/extension/debug_overlay.hpp"
#include "platform/godot/extension/graphics_settings_adapter.hpp"
#include "platform/godot/rendering/godot_scene_presentation.hpp"
#include <algorithm>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <stdexcept>

namespace roadwars {
namespace {
void write_json(const godot::String& path, const godot::Dictionary& data) {
    auto file = godot::FileAccess::open(path, godot::FileAccess::WRITE);
    if (file.is_null())
        throw std::runtime_error("Cannot write capture metadata");
    file->store_string(godot::JSON::stringify(data, "  "));
    file->flush();
    if (file->get_error() != godot::OK)
        throw std::runtime_error("Capture metadata write failed");
}
// Small bitmap lettering for comparison headers. Source PNGs remain untouched.
void header(godot::Ref<godot::Image> image, int x, int y, const char* label, int scale) {
    constexpr const char* alphabet = "ORIGINALENHCD";
    constexpr std::array<std::array<unsigned, 7>, 13> glyphs{{{{14, 17, 17, 17, 17, 17, 14}},
                                                              {{30, 17, 17, 30, 20, 18, 17}},
                                                              {{14, 4, 4, 4, 4, 4, 14}},
                                                              {{14, 17, 16, 23, 17, 17, 14}},
                                                              {{14, 4, 4, 4, 4, 4, 14}},
                                                              {{17, 25, 21, 19, 17, 17, 17}},
                                                              {{14, 17, 17, 31, 17, 17, 17}},
                                                              {{16, 16, 16, 16, 16, 16, 31}},
                                                              {{31, 16, 16, 30, 16, 16, 31}},
                                                              {{17, 25, 21, 19, 17, 17, 17}},
                                                              {{17, 17, 17, 31, 17, 17, 17}},
                                                              {{14, 17, 16, 16, 16, 17, 14}},
                                                              {{30, 17, 17, 17, 17, 17, 30}}}};
    for (const char* p = label; *p; ++p, x += 6 * scale) {
        const auto found = std::string_view(alphabet).find(*p);
        if (found == std::string_view::npos)
            continue;
        for (int row = 0; row < 7; ++row)
            for (int column = 0; column < 5; ++column)
                if (glyphs[found][row] & (1u << (4 - column)))
                    image->fill_rect({x + column * scale, y + row * scale, scale, scale},
                                     godot::Color(1, 1, 1, 1));
    }
}
} // namespace
void TrackViewerController::begin_capture(bool pair) {
    if (capture_.active)
        return;
    focus_lost();
    capture_ = {};
    capture_.original_enhanced = enhanced();
    capture_.original_hidden = hidden_;
    capture_.original_playing = playing_;
    capture_.size = host_.get_viewport()->get_visible_rect().size;
    capture_.metadata = serialize();
    const auto settings = graphics_.current_settings();
    godot::Dictionary quality;
    quality["width"] = int(capture_.size.x);
    quality["height"] = int(capture_.size.y);
    quality["render_scale"] = settings.render_scale;
    quality["aa"] = int(settings.aa);
    quality["car_detail"] = settings.car_detail;
    quality["tree_shader"] = settings.tree_shader;
    quality["texture_quality"] = int(settings.texture_quality);
    quality["filtering"] = int(settings.texture_filtering);
    quality["enhanced_shadows"] = settings.enhanced.shadows;
    quality["enhanced_local_lights"] = settings.enhanced.local_lights;
    quality["enhanced_fog"] = settings.enhanced.fog;
    quality["enhanced_glow"] = settings.enhanced.glow;
    quality["enhanced_shafts"] = settings.enhanced.shafts;
    capture_.metadata["capture_quality"] = quality;
    auto timestamp =
        godot::Time::get_singleton()->get_datetime_string_from_system().replace(":", "-");
    capture_.directory = "user://trackviewer/screenshots/" + timestamp + "-" +
                         godot::String::num_uint64(godot::Time::get_singleton()->get_ticks_usec()) +
                         "/";
    if (godot::DirAccess::make_dir_recursive_absolute(capture_.directory) != godot::OK) {
        status_ = "Cannot create the screenshot directory.";
        return;
    }
    if (pair && !switch_pipeline(false))
        return;
    capture_.pair = pair;
    capture_.active = true;
    playing_ = false;
    overlay_.ui().hidden = true;
    status_ = "Preparing clean capture...";
}
void TrackViewerController::finish_capture(std::string message) {
    const auto original = capture_.original_enhanced;
    hidden_ = capture_.original_hidden;
    playing_ = capture_.original_playing;
    capture_.active = false;
    capture_.original.unref();
    switch_pipeline(original);
    overlay_.ui().hidden = hidden_;
    status_ = std::move(message);
}
void TrackViewerController::post_draw() {
    if (!capture_.active)
        return;
    try {
        const auto frame = godot::Engine::get_singleton()->get_process_frames();
        if (frame == last_draw_frame_)
            return;
        last_draw_frame_ = frame;
        if (host_.get_viewport()->get_visible_rect().size != capture_.size)
            throw std::runtime_error("Capture cancelled because the viewport was resized");
        if (++capture_.frames > 180)
            throw std::runtime_error("Capture timed out waiting for rendering");
        auto* server = godot::RenderingServer::get_singleton();
        std::uint64_t compilations{};
        for (int i = 0; i < 5; ++i)
            compilations +=
                server->get_rendering_info(static_cast<godot::RenderingServer::RenderingInfo>(
                    godot::RenderingServer::RENDERING_INFO_PIPELINE_COMPILATIONS_CANVAS + i));
        capture_.stable = compilations == capture_.compilations ? capture_.stable + 1 : 0;
        capture_.compilations = compilations;
        if (capture_.frames < 16 || capture_.stable < 3)
            return;
        const godot::Ref<godot::Texture2D> texture = host_.get_viewport()->call("get_texture");
        const auto image = texture->get_image();
        if (image.is_null() || image->is_empty())
            throw std::runtime_error("No rendered capture image is available");
        image->convert(godot::Image::FORMAT_RGBA8);
        if (!capture_.pair) {
            const auto name = enhanced() ? "enhanced.png" : "original.png";
            if (image->save_png(capture_.directory + name) != godot::OK)
                throw std::runtime_error("PNG write failed");
            capture_.metadata["image"] = name;
            write_json(capture_.directory + "capture.json", capture_.metadata);
            finish_capture("Saved " + std::string(capture_.directory.utf8().get_data()));
        } else if (capture_.stage == 0) {
            capture_.original = image;
            if (!switch_pipeline(true))
                throw std::runtime_error(status_);
            capture_.stage = 1;
            capture_.frames = 0;
            capture_.stable = 0;
        } else {
            if (capture_.original->get_size() != image->get_size())
                throw std::runtime_error("Comparison images have different dimensions");
            const int width = image->get_width(), height = image->get_height();
            const int text_scale = std::clamp(width / 400, 2, 6);
            const int header_height = text_scale * 13;
            auto comparison = godot::Image::create_empty(width * 2, height + header_height, false,
                                                         godot::Image::FORMAT_RGBA8);
            comparison->fill(godot::Color(.035, .045, .065, 1));
            comparison->blit_rect(capture_.original, {0, 0, width, height}, {0, header_height});
            comparison->blit_rect(image, {0, 0, width, height}, {width, header_height});
            header(comparison, text_scale * 3, text_scale * 3, "ORIGINAL", text_scale);
            header(comparison, width + text_scale * 3, text_scale * 3, "ENHANCED", text_scale);
            if (capture_.original->save_png(capture_.directory + "original.png") != godot::OK ||
                image->save_png(capture_.directory + "enhanced.png") != godot::OK ||
                comparison->save_png(capture_.directory + "comparison.png") != godot::OK)
                throw std::runtime_error("Comparison PNG write failed");
            capture_.metadata["matched_state"] = true;
            capture_.metadata["original"] = "original.png";
            capture_.metadata["enhanced_image"] = "enhanced.png";
            write_json(capture_.directory + "capture.json", capture_.metadata);
            finish_capture("Saved matched Original / Enhanced comparison: " +
                           std::string(capture_.directory.utf8().get_data()));
        }
    } catch (const std::exception& error) {
        finish_capture(std::string("Capture failed: ") + error.what());
    }
}
} // namespace roadwars
