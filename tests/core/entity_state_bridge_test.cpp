#include "game_src/core/entity_state_bridge.hpp"
#include <limits>
#include <stdexcept>

using namespace roadwars;
namespace {
void require(bool value) {
    if (!value)
        throw std::runtime_error("Entity state publication contract failed");
}
template <class Action> void rejects(Action action) {
    bool rejected = false;
    try {
        action();
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected);
}
} // namespace
void test_incremental_snapshot() {
    EntityStateBridge bridge;
    for (std::uint64_t id = 1; id <= 1000; ++id)
        bridge.create({id}, {id + 1000}, 7);
    bridge.publish();
    const auto* storage = bridge.current().entities.data();
    const auto frozen = bridge.current();
    Transform pose;
    pose.origin.x = 42;
    bridge.stage({1000}, pose);
    bridge.set_visible({2}, false);
    bridge.set_camera_hidden({3}, true);
    bridge.set_asset({4}, {3000});
    // Staged state must not change the complete committed frame before publication.
    for (const auto& e : bridge.current().entities) {
        require(e.transform.origin.x == 0);
        require(e.visible && !e.camera_hidden);
    }
    bridge.retire({1});
    bridge.retire({5});
    bridge.publish();
    require(bridge.current().entities.data() == storage && bridge.current().entities.size() == 998);
    for (const auto& e : bridge.current().entities) {
        require(e.id.value != 1 && e.id.value != 5);
        if (e.id.value == 1000)
            require(e.transform.origin.x == 42);
        if (e.id.value == 2)
            require(!e.visible);
        if (e.id.value == 3)
            require(e.camera_hidden);
        if (e.id.value == 4)
            require(e.asset.value == 3000);
    }
    require(frozen.entities.size() == 1000 && frozen.entities.back().transform.origin.x == 0);
    // A retired middle slot moves the last entity; its next delta must still find that entity.
    pose.origin.x = 84;
    bridge.stage({1000}, pose);
    bridge.publish();
    for (const auto& e : bridge.current().entities)
        if (e.id.value == 1000)
            require(e.transform.origin.x == 84);
    bridge.set_visible({2}, true);
    bridge.retire({2});
    bridge.create({1001}, {4000}, 8);
    bridge.publish();
    require(bridge.current().entities.size() == 998);
    bridge.reset();
    require(bridge.current().entities.empty());
}
int main() {
    test_incremental_snapshot();
    EntityStateBridge bridge;
    rejects([&] { bridge.create({}, {1}, 0); });
    rejects([&] { bridge.create({1}, {}, 0); });
    bridge.create({1}, {10}, 0);
    bridge.create({2}, {20}, 0);
    rejects([&] { bridge.create({1}, {30}, 0); });
    Transform pose;
    pose.origin.x = 7;
    bridge.stage({1}, pose);
    bridge.stage_camera(pose, 60);
    bridge.set_visible({2}, false);
    require(bridge.current().entities.empty());
    bridge.publish();
    const auto first = bridge.current();
    require(first.sequence == 1 && first.created.size() == 2 && first.entities.size() == 2);
    pose.origin.x = 9;
    bridge.stage({1}, pose);
    bridge.set_asset({2}, {21});
    bridge.set_camera_hidden({1}, true);
    require(bridge.current().transforms.front().transform.origin.x == 7);
    bridge.publish();
    require(bridge.current().sequence == 2 && bridge.current().created.empty());
    require(first.transforms.front().transform.origin.x == 7);
    const auto committed = bridge.current();
    for (const auto& entity : committed.entities) {
        if (entity.id.value == 1)
            require(entity.transform.origin.x == 9 && entity.camera_hidden);
        else
            require(entity.asset.value == 21 && !entity.visible);
    }
    pose.origin.x = std::numeric_limits<float>::quiet_NaN();
    rejects([&] { bridge.stage({1}, pose); });
    rejects([&] { bridge.stage_camera({}, 180); });
    rejects([&] { bridge.stage_camera(pose, 60); });
    rejects([&] { bridge.stage({99}, {}); });
    bridge.stage({1}, {});
    bridge.stage({2}, {});
    bridge.retire({1});
    bridge.publish();
    require(bridge.current().retired.size() == 1 && bridge.current().entities.size() == 1);
    require(bridge.current().transforms.size() == 1);
    require(bridge.current().transforms.front().entity.value == 2);
    rejects([&] { bridge.create({1}, {10}, 0); });
    const auto generation = bridge.current().generation;
    bridge.reset();
    require(bridge.current().generation == generation + 1 && bridge.model_count() == 0);
    bridge.create({1}, {10}, 0);
    bridge.retire({1});
    bridge.publish();
    require(bridge.current().entities.empty() && bridge.current().created.size() == 1 &&
            bridge.current().retired.size() == 1);
}
