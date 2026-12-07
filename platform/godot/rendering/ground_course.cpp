#include "platform/godot/rendering/godot_scene_presentation.hpp"
#include "game_src/unresolved/race_route.hpp"
#include "game_src/unresolved/track_collision.hpp"
#include "platform/godot/rendering/coordinate_conversion.hpp"
#include <godot_cpp/classes/display_server.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace roadwars {
void GodotScenePresentation::set_ground_course(const RaceRoute& route, const TrackCollision& terrain) {
    if (ground_materials_.empty() || godot::DisplayServer::get_singleton()->get_name() == "headless")
        return;
    const auto render_position = [this](Vec3 p) { return original_coordinates_ ? original_to_godot(p) : p; };
    const auto gate = [&](const RaceRoutePoint& p) {
        Vec3 line{p.center.x + p.lateral.x * p.optimal_offset, (p.left.y + p.right.y) * .5f,
                  p.center.z + p.lateral.z * p.optimal_offset};
        // Serialized centers lie in the XZ plane, including on raised roads.
        const auto hit = terrain.sample(line);
        if (hit.hit) line.y = hit.point.y;
        const auto v = render_position(line);
        const auto left = render_position(p.left), right = render_position(p.right);
        return GroundGate{{v.x, v.y, v.z}, {left.x, left.z}, {right.x, right.z}};
    };
    const auto nodes = route.nodes();
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto& a = nodes[i];
        const auto& b = nodes[(i + 1) % nodes.size()];
        const auto append = [&](const RaceRoutePoint& first, const RaceRoutePoint& last) {
            GroundSegment segment{gate(first), gate(last)};
            if (segment.a.line.distance_squared_to(segment.b.line) > .01f)
                ground_segments_.push_back(segment);
        };
        append(a.main, b.main);
        if (a.branch || b.branch)
            append(a.branch ? *a.branch : a.main, b.branch ? *b.branch : b.main);
    }
    if (classic_active()) {
        bake_ground_course();
        for (const auto& [id, material] : materials_) configure_cloud_shadow(material);
        for (const auto& [id, entry] : instance_color_materials_) configure_cloud_shadow(entry.material);
    }
}

void GodotScenePresentation::bake_ground_course() {
    using namespace godot;
    if (ground_cells_.is_valid() || ground_segments_.empty()) return;
    const auto xz = [](Vector3 v) { return Vector2(v.x, v.z); };
    Vector2 lo = xz(ground_segments_.front().a.line), hi = lo;
    for (const auto& s : ground_segments_) {
        lo = lo.min(xz(s.a.line)).min(xz(s.b.line));
        hi = hi.max(xz(s.a.line)).max(xz(s.b.line));
    }
    const float reach = ground_path_shape_.z * 1.4f + 2.f;
    const Vector2 margin(reach, reach);
    lo -= margin;
    hi += margin;
    const float cell = std::max({6.f, (hi.x-lo.x)/512.f, (hi.y-lo.y)/512.f});
    const int width = int(std::ceil((hi.x-lo.x)/cell)), height = int(std::ceil((hi.y-lo.y)/cell));
    struct Candidate { float distance = std::numeric_limits<float>::max(); int index = 0; };
    std::vector<std::array<Candidate, 4>> cells(width * height);
    auto lines = Image::create_empty(3, int(ground_segments_.size()), false, Image::FORMAT_RGBAF);
    for (size_t i = 0; i < ground_segments_.size(); ++i) {
        const auto& [a,b] = ground_segments_[i];
        const auto start = xz(a.line), end = xz(b.line), axis = end-start;
        if (axis.length_squared() < .01f) continue;
        const Vector2 normal = Vector2(-axis.y, axis.x).normalized();
        const auto extents = [&](const GroundGate& g) {
            const float u = (g.left-xz(g.line)).dot(normal), v = (g.right-xz(g.line)).dot(normal);
            return Vector2(std::max(.9f,-std::min(u,v)), std::max(.9f,std::max(u,v)));
        };
        const auto aw = extents(a), bw = extents(b);
        lines->set_pixel(0, int(i), Color(a.line.x,a.line.y,a.line.z,aw.x));
        lines->set_pixel(1, int(i), Color(b.line.x,b.line.y,b.line.z,bw.x));
        lines->set_pixel(2, int(i), Color(aw.y,bw.y,0,0));
        const auto low = (start.min(end)-margin-lo)/cell, high = (start.max(end)+margin-lo)/cell;
        for (int z = std::max(0,int(low.y)); z <= std::min(height-1,int(high.y)); ++z) {
            for (int x = std::max(0,int(low.x)); x <= std::min(width-1,int(high.x)); ++x) {
                const auto delta = lo + Vector2(x+.5f,z+.5f)*cell-start;
                const float t = std::clamp(delta.dot(axis)/axis.length_squared(),0.f,1.f);
                Candidate next{(delta-axis*t).length_squared(), int(i)+1};
                for (auto& slot : cells[z*width+x])
                    if (next.distance < slot.distance) std::swap(slot, next);
            }
        }
    }
    auto grid = Image::create_empty(width,height,false,Image::FORMAT_RGBAF);
    for (int z=0; z<height; ++z) for (int x=0; x<width; ++x) {
        const auto& c = cells[z*width+x];
        grid->set_pixel(x,z,Color(c[0].index,c[1].index,c[2].index,c[3].index));
    }
    ground_bounds_ = {lo.x,lo.y,1.f/(width*cell),1.f/(height*cell)};
    ground_cells_ = ImageTexture::create_from_image(grid);
    ground_lines_ = ImageTexture::create_from_image(lines);
}
} // namespace roadwars
