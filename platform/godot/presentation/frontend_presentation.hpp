#pragma once
#include "game_src/interfaces/frontend_presentation.hpp"
#include "platform/godot/presentation/scene_state.hpp"

namespace roadwars {
struct GodotFrontendLayer final : FrontendLayer {
    std::vector<UiImage> images;
};
FrontendLayerState capture_frontend_layer(std::span<const UiImage>);
std::span<const UiImage> frontend_images(const FrontendLayerState&);
std::unique_ptr<FrontendPresentation> make_frontend_presentation(ResourceStore&, SceneState&);
} // namespace roadwars
