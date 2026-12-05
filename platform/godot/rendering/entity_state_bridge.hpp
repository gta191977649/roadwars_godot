#pragma once

#include "game_src/core/entity_state_bridge.hpp"
#include <godot_cpp/classes/node3d.hpp>
#include <string_view>

namespace roadwars {
// Previous and current simulation samples are independent of the last displayed pose.
struct EntityPose {
    godot::Transform3D previous, current, presented;
};

class GodotEntityStateBridge : public EntityStateBridge {
  public:
    explicit GodotEntityStateBridge(godot::Node& host) {
        root_ = attach<godot::Node3D>(host, "Presentation");
    }
    ~GodotEntityStateBridge() { memdelete(root_); }
    GodotEntityStateBridge(const GodotEntityStateBridge&) = delete;
    GodotEntityStateBridge& operator=(const GodotEntityStateBridge&) = delete;

    template <class T> static T* attach(godot::Node& parent, const godot::String& name) {
        auto* node = memnew(T);
        node->set_name(name);
        parent.add_child(node);
        return node;
    }

    template <class T> T* create_node(const godot::String& name, godot::Node* parent = nullptr) {
        return attach<T>(parent ? *parent : *root_, name);
    }

    void begin_model(std::string_view name) {
        const auto label = godot::String::utf8(name.data(), name.size()).validate_node_name();
        model_ =
            create_node<godot::Node3D>(label.is_empty() ? godot::String("Model") : label, model_);
    }
    void end_model() {
        auto* finished = model_;
        auto* parent = finished->get_parent();
        model_ = parent == root_ ? nullptr : godot::Object::cast_to<godot::Node3D>(parent);
        if (!finished->get_child_count())
            memdelete(finished);
    }
    godot::Node3D* model_parent() const { return model_; }

    // Loading and shop previews can replace a subtree without restarting the host.
    void retire_mesh(godot::Node3D* node) {
        auto* parent = node->get_parent();
        memdelete(node);
        while (parent != root_ && parent != model_ && !parent->get_child_count()) {
            auto* next = parent->get_parent();
            memdelete(parent);
            parent = next;
        }
    }

    static void interpolate(EntityPose& state, godot::Node3D& node, float alpha) {
        state.presented = state.previous.interpolate_with(state.current, alpha);
        node.set_transform(state.presented);
    }

  private:
    godot::Node3D* root_;
    godot::Node3D* model_{};
};
} // namespace roadwars
