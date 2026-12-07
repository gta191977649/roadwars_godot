#include "platform/godot/presentation/frontend_presentation.hpp"
#include "platform/godot/presentation/frontend_canvas.hpp"
#include "platform/godot/presentation/frontend_scene.hpp"
#include "platform/godot/presentation/frontend_video.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <stdexcept>

namespace roadwars {
namespace {
class GodotFrontendMovie final : public FrontendMovie {
  public:
    explicit GodotFrontendMovie(SceneState& renderer) : state_(renderer) {
        static std::atomic<std::uint64_t> next{1};
        id_ = next.fetch_add(1);
    }
    ~GodotFrontendMovie() override {
        if (frame_.texture.value) {
            state_.ui_images({});
            state_.erase_texture(frame_.texture);
        }
    }
    std::uint64_t request_id() const override { return id_; }
    double duration() const override { return decoder_.duration(); }
    FrontendMovieEvent advance_to(double seconds) override {
        if (!std::isfinite(seconds) || seconds < 0)
            return {id_, false, Result::invalid_argument};
        return {id_, seconds + 1e-10 >= duration(), Result::ok};
    }
    const FrontendVideoAudio* audio() const override { return &decoder_.audio(); }
    Result open(std::span<const std::byte> bytes, std::string& error) {
        return decoder_.open(bytes, error);
    }
    Result sample(double seconds, GodotFrontendCanvas& canvas, HudRect destination) {
        if (!std::isfinite(seconds) || seconds < 0 || !decoder_.frame_count())
            return Result::invalid_argument;
        const auto index = std::min(decoder_.frame_count() - 1,
            static_cast<std::size_t>(std::min(seconds / duration(), 1.0) * decoder_.frame_count()));
        if (!index_ || *index_ != index) {
            Bitmap frame;
            auto result = decoder_.frame_at(seconds, frame);
            if (result != Result::ok)
                return result;
            const auto stride = static_cast<std::size_t>(frame.width) * 4;
            for (std::size_t y = 0; y < frame.height / 2; ++y)
                for (std::size_t x = 0; x < stride; ++x)
                    std::swap(frame.rgba[y * stride + x],
                        frame.rgba[(frame.height - 1 - y) * stride + x]);
            canvas.release(frame_);
            if ((result = canvas.bitmap(frame, frame_)) != Result::ok)
                return result;
            index_ = index;
        }
        // Fit the decoded movie inside its authored destination without distortion.
        const float scale = std::min(float(destination.width) / frame_.width,
                                     float(destination.height) / frame_.height);
        const int width = static_cast<int>(frame_.width * scale);
        const int height = static_cast<int>(frame_.height * scale);
        canvas.sprite(frame_, {destination.x + (destination.width - width) / 2,
                               destination.y + (destination.height - height) / 2, width, height});
        return Result::ok;
    }
  private:
    SceneState& state_;
    std::uint64_t id_{};
    FrontendVideo decoder_;
    FrontendSprite frame_;
    std::optional<std::size_t> index_;
};

class GodotFrontendPresentation final : public FrontendPresentation {
  public:
    GodotFrontendPresentation(ResourceStore& resources, SceneState& renderer)
        : resources_(resources), state_(renderer), canvas_(resources, renderer) {}
    FrontendCanvas& canvas() override { return canvas_; }
    std::unique_ptr<FrontendScene> create_scene() override {
        return std::make_unique<GodotFrontendScene>(resources_, state_);
    }
    Result open_movie(std::string_view path, std::unique_ptr<FrontendMovie>& output,
                      std::string& error) override {
        std::vector<std::byte> bytes;
        auto result = resources_.read(path, bytes);
        if (result != Result::ok) {
            error = "Publisher video unavailable: " + std::string(path);
            return result;
        }
        auto movie = std::make_unique<GodotFrontendMovie>(state_);
        result = movie->open(bytes, error);
        if (result == Result::ok)
            output = std::move(movie);
        return result;
    }
  private:
    ResourceStore& resources_;
    SceneState& state_;
    GodotFrontendCanvas canvas_;
};
} // namespace

FrontendLayerState capture_frontend_layer(std::span<const UiImage> images) {
    auto layer = std::make_shared<GodotFrontendLayer>();
    layer->images.assign(images.begin(), images.end());
    return layer;
}
std::span<const UiImage> frontend_images(const FrontendLayerState& layer) {
    if (!layer)
        return {};
    const auto* native = dynamic_cast<const GodotFrontendLayer*>(layer.get());
    if (!native)
        throw std::invalid_argument("Frontend layer belongs to another presentation backend");
    return native->images;
}
std::unique_ptr<FrontendPresentation> make_frontend_presentation(ResourceStore& resources,
                                                               SceneState& renderer) {
    return std::make_unique<GodotFrontendPresentation>(resources, renderer);
}
FrontendLayerState GodotFrontendCanvas::commands() const {
    return capture_frontend_layer(commands_);
}
void GodotFrontendCanvas::append(const FrontendLayerState& layer) {
    append(frontend_images(layer));
}
void GodotFrontendCanvas::sprite_region(const FrontendSprite& source, HudRect region,
                                       HudRect destination, std::array<float, 4> color) {
    if (source.width <= 0 || source.height <= 0) {
        frame_result_ = Result::invalid_argument;
        return;
    }
    sprite(source, destination);
    auto& quad = commands_.back();
    const float left = static_cast<float>(region.x) / source.width;
    const float right = static_cast<float>(region.x + region.width) / source.width;
    const float top = 1 - static_cast<float>(region.y) / source.height;
    const float bottom = 1 - static_cast<float>(region.y + region.height) / source.height;
    quad.atlas = {left, top, right, bottom};
    quad.top = quad.bottom = color;
}
Result GodotFrontendCanvas::movie(FrontendMovie& movie, double seconds, HudRect destination) {
    auto* native = dynamic_cast<GodotFrontendMovie*>(&movie);
    if (!native)
        return Result::invalid_argument;
    return native->sample(seconds, *this, destination);
}
} // namespace roadwars
