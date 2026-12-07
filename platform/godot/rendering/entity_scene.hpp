#pragma once

#include <godot_cpp/classes/node3d.hpp>
#include <string_view>
#include <unordered_map>
#include <cstdint>

namespace roadwars {
// Previous and current simulation samples are independent of the last displayed pose.
struct EntityPose {
    godot::Transform3D previous, current, presented;
};

class GodotEntityScene {
  public:
    explicit GodotEntityScene(godot::Node& host) {
        root_ = attach<godot::Node3D>(host, "Presentation");
    }
    ~GodotEntityScene() { memdelete(root_); }
    GodotEntityScene(const GodotEntityScene&) = delete;
    GodotEntityScene& operator=(const GodotEntityScene&) = delete;

    template <class T> static T* attach(godot::Node& parent, const godot::String& name) {
        auto* node = memnew(T);
        node->set_name(name);
        parent.add_child(node);
        return node;
    }

    template <class T> T* create_node(const godot::String& name, godot::Node* parent = nullptr) {
        return attach<T>(parent ? *parent : *root_, name);
    }

    godot::Node3D* create_group(const godot::String& name, godot::Node* parent) {
        auto* node=create_node<godot::Node3D>(name,parent);groups_[node]=next_group_++;return node;
    }
    std::uint64_t group_id(const godot::Node* node) const {
        const auto found = groups_.find(node);
        return found == groups_.end() ? 0 : found->second;
    }
    godot::Node3D* root() const { return root_; }

    void retire_group(godot::Node3D* node) { groups_.erase(node);memdelete(node); }

    static void interpolate(EntityPose& state, godot::Node3D& node, float alpha) {
        state.presented = state.previous.interpolate_with(state.current, alpha);
        node.set_transform(state.presented);
    }

  private:
    std::unordered_map<const godot::Node*, std::uint64_t> groups_;
    std::uint64_t next_group_{1};
    godot::Node3D* root_;
};
} // namespace roadwars
