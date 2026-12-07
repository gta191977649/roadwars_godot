#pragma once
#include "game_src/interfaces/presentation_state.hpp"
#include <cmath>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace roadwars {
// Each published delta contains the last sample of each changed entity in this simulation step.
// Static track geometry is registered once and is absent from subsequent deltas.
struct EntityFrame {
    std::uint64_t generation{1}, sequence{};
    struct Entity {
        EntityId id;
        VisualAssetId asset;
        std::uint64_t parent{};
        Transform transform;
        bool visible{true}, camera_hidden{};
    };
    // Complete committed state plus ordered lifetime changes and pose deltas.
    std::vector<Entity> entities;
    std::vector<EntityId> created, retired;
    struct Pose {
        EntityId entity;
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
    VisualAssetId mesh;
    std::uint64_t parent{};
    bool visible{true};
    bool camera_hidden{};
    std::optional<std::size_t> pending_pose;
    Transform transform;
    bool pending_metadata{};
};

class EntityStateBridge {
  public:
    const ModelEntityState& create(EntityId id, VisualAssetId mesh, std::uint64_t parent) {
        if (!id.value || !mesh.value || models_.contains(id.value) ||
            retired_ids_.contains(id.value))
            throw std::invalid_argument("Invalid, duplicate or reused presentation identity");
        auto& model = models_.emplace(id.value, ModelEntityState{mesh, parent}).first->second;
        pending_.created.push_back(id);
        dirty_ = true;
        return model;
    }
    void retire(EntityId id) {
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
        retired_ids_.insert(id.value);
        pending_.retired.push_back(id);
        dirty_ = true;
    }
    const ModelEntityState& model(EntityId id) const { return models_.at(id.value); }
    void set_visible(EntityId id, bool visible) {
        auto& state = models_.at(id.value);
        if (state.visible == visible)
            return;
        state.visible = visible;
        mark_metadata(id, state);
    }
    void set_camera_hidden(EntityId id, bool hidden) {
        auto& state = models_.at(id.value);
        if (state.camera_hidden == hidden)
            return;
        state.camera_hidden = hidden;
        mark_metadata(id, state);
    }
    void set_asset(EntityId id, VisualAssetId asset) {
        if (!asset.value)
            throw std::invalid_argument("Invalid presentation asset identity");
        auto& state = models_.at(id.value);
        if (state.mesh.value == asset.value)
            return;
        state.mesh = asset;
        mark_metadata(id, state);
    }
    std::size_t model_count() const { return models_.size(); }
    std::size_t camera_hidden_count() const {
        std::size_t count = 0;
        for (const auto& [id, model] : models_)
            count += model.camera_hidden;
        return count;
    }
    void stage(EntityId id, const Transform& pose) {
        validate(pose);
        auto& model = models_.at(id.value);
        model.transform = pose;
        auto& slot = model.pending_pose;
        if (slot) {
            pending_.transforms[*slot].transform = pose;
        } else {
            slot = pending_.transforms.size();
            pending_.transforms.push_back({id, pose});
        }
    }
    void stage_camera(const Transform& transform, float fov) {
        validate(transform);
        if (!std::isfinite(fov) || fov <= 0 || fov >= 180)
            throw std::invalid_argument("Invalid presentation camera projection");
        pending_.camera = EntityFrame::Camera{transform, fov};
    }
    bool has_pending() const { return dirty_ || pending_.camera || !pending_.transforms.empty(); }
    void publish() {
        // Maintain the complete committed snapshot in place. Static world entities are not
        // recopied at simulation frequency; only lifecycle, metadata and pose changes visit it.
        for (const auto id : pending_.retired) {
            const auto found = committed_slots_.find(id.value);
            if (found == committed_slots_.end())
                continue;
            const auto slot = found->second;
            if (slot + 1 != current_.entities.size()) {
                current_.entities[slot] = current_.entities.back();
                committed_slots_.at(current_.entities[slot].id.value) = slot;
            }
            current_.entities.pop_back();
            committed_slots_.erase(found);
        }
        current_.entities.reserve(models_.size());
        for (const auto id : pending_.created) {
            const auto found = models_.find(id.value);
            if (found == models_.end())
                continue;
            const auto& state = found->second;
            committed_slots_.emplace(id.value, current_.entities.size());
            current_.entities.push_back({id, state.mesh, state.parent, state.transform,
                                         state.visible, state.camera_hidden});
        }
        for (const auto id : pending_metadata_) {
            const auto found = models_.find(id.value);
            if (found == models_.end())
                continue;
            auto& state = found->second;
            auto& committed = current_.entities.at(committed_slots_.at(id.value));
            committed.asset = state.mesh;
            committed.visible = state.visible;
            committed.camera_hidden = state.camera_hidden;
            state.pending_metadata = false;
        }
        for (const auto& pose : pending_.transforms) {
            current_.entities.at(committed_slots_.at(pose.entity.value)).transform = pose.transform;
            models_.at(pose.entity.value).pending_pose.reset();
        }
        ++current_.sequence;
        current_.transforms.swap(pending_.transforms);
        pending_.transforms.clear();
        current_.created.swap(pending_.created);
        pending_.created.clear();
        current_.retired.swap(pending_.retired);
        pending_.retired.clear();
        current_.camera = std::exchange(pending_.camera, std::nullopt);
        pending_metadata_.clear();
        dirty_ = false;
    }
    const EntityFrame& current() const { return current_; }
    void reset() {
        const auto generation = current_.generation + 1;
        models_.clear();
        retired_ids_.clear();
        committed_slots_.clear();
        pending_metadata_.clear();
        current_ = {};
        pending_ = {};
        current_.generation = generation;
        pending_.generation = generation;
        dirty_ = false;
    }

  private:
    void mark_metadata(EntityId id, ModelEntityState& state) {
        if (!state.pending_metadata) {
            pending_metadata_.push_back(id);
            state.pending_metadata = true;
        }
        dirty_ = true;
    }
    std::unordered_map<std::uint64_t, std::size_t> committed_slots_;
    std::vector<EntityId> pending_metadata_;
    static void validate(const Transform& pose) {
        const auto finite = [](Vec3 v) {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        };
        if (!finite(pose.origin) || !finite(pose.basis[0]) || !finite(pose.basis[1]) ||
            !finite(pose.basis[2]))
            throw std::invalid_argument("Nonfinite presentation transform");
    }
    bool dirty_{};
    std::unordered_set<std::uint64_t> retired_ids_;
    std::unordered_map<std::uint64_t, ModelEntityState> models_;
    EntityFrame current_, pending_;
};
} // namespace roadwars
