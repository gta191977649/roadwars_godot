#pragma once
#include "game_src/interfaces/host.hpp"
#include <unordered_map>
#include <utility>

namespace roadwars {
// Each published delta contains the last sample of each changed entity in this simulation step.
// Static track geometry is registered once and is absent from subsequent deltas.
struct EntityFrame {
    struct Pose {
        InstanceHandle entity;
        Transform transform;
    };
    std::vector<Pose> transforms;
    struct Camera {
        Transform transform;
        float vertical_fov{};
    };
    std::optional<Camera> camera;
};

struct ModelEntityState {
    MeshHandle mesh;
    std::uint64_t parent{};
    bool visible{true};
    bool camera_hidden{};
    std::optional<std::size_t> pending_pose;
};

class EntityStateBridge {
  public:
    ModelEntityState& create(InstanceHandle id, MeshHandle mesh, std::uint64_t parent) {
        return models_.emplace(id.value, ModelEntityState{mesh, parent}).first->second;
    }
    void retire(InstanceHandle id) {
        const auto found = models_.find(id.value);
        if (found == models_.end())
            return;
        if (const auto slot = found->second.pending_pose) {
            auto& last = pending_.transforms.back();
            pending_.transforms[*slot] = last;
            models_.at(last.entity.value).pending_pose = *slot;
            pending_.transforms.pop_back();
        }
        models_.erase(found);
    }
    ModelEntityState& model(InstanceHandle id) { return models_.at(id.value); }
    std::size_t camera_hidden_count() const {
        std::size_t count = 0;
        for (const auto& [id, model] : models_)
            count += model.camera_hidden;
        return count;
    }
    void stage(InstanceHandle id, const Transform& pose) {
        auto& slot = model(id).pending_pose;
        if (slot) {
            pending_.transforms[*slot].transform = pose;
        } else {
            slot = pending_.transforms.size();
            pending_.transforms.push_back({id, pose});
        }
    }
    void stage_camera(const Transform& transform, float fov) {
        pending_.camera = EntityFrame::Camera{transform, fov};
    }
    bool has_pending() const { return pending_.camera || !pending_.transforms.empty(); }
    void publish() {
        for (const auto& pose : pending_.transforms)
            model(pose.entity).pending_pose.reset();
        std::swap(current_, pending_);
        pending_.transforms.clear();
        pending_.camera.reset();
    }
    const EntityFrame& current() const { return current_; }

  private:
    std::unordered_map<std::uint64_t, ModelEntityState> models_;
    EntityFrame current_, pending_;
};
} // namespace roadwars
