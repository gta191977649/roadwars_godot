#include "platform/godot/rendering/godot_scene_presentation.hpp"
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace roadwars {
void GodotScenePresentation::prepare_track_cover() {
    using namespace godot;
    cover_prepared_ = true;
    if (DisplayServer::get_singleton()->get_name() == "headless") return;
    struct Triangle { Vector3 a, b, c; bool road; };
    std::vector<Triangle> triangles;
    Vector2 lo(1e20f, 1e20f), hi(-1e20f, -1e20f);
    for (auto id : static_instances_) {
        const auto part = mesh_materials_.find(entity_states_.model({id}).mesh.value);
        if (part == mesh_materials_.end()) continue;
        const auto& settings = surface_settings_.at(part->second);
        if (!settings.texture_name.starts_with("Tracks/") || settings.billboard_y ||
            !settings.depth_test || !(settings.alpha_mode == AlphaMode::opaque || settings.opaque_alpha_only)) continue;
        const auto* node = instances_.at(id);
        const auto arrays = node->get_mesh()->surface_get_arrays(0);
        const PackedVector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
        const PackedInt32Array indices = arrays[Mesh::ARRAY_INDEX];
        const auto pose = node->get_global_transform();
        const auto path = String::utf8(settings.texture_name.c_str()).to_lower();
        const bool road = path == "tracks/jackknife/world/roadtun.bmp" ||
                          path == "tracks/jackknife/world/xtunstrp.bmp";
        for (int i = 0; i + 2 < indices.size(); i += 3) {
            Triangle t{pose.xform(vertices[indices[i]]), pose.xform(vertices[indices[i+1]]),
                       pose.xform(vertices[indices[i+2]]), road};
            const auto normal = (t.b-t.a).cross(t.c-t.a);
            if (std::abs(normal.y) < .35f * normal.length() || std::abs(normal.y) < .001f) continue;
            triangles.push_back(t);
            for (const auto& v : {t.a, t.b, t.c}) {
                lo = lo.min(Vector2(v.x, v.z));
                hi = hi.max(Vector2(v.x, v.z));
            }
        }
    }
    std::vector<InstanceHandle> parts;
    for (auto id : static_instances_) parts.push_back({id});
    std::sort(parts.begin(), parts.end(), [](auto a, auto b) { return a.value < b.value; });
    auto& bake = interiors_[0];
    bake.label = enhanced_track_;
    bake_interior(bake, parts);
    activate_interior(&bake);
    if (triangles.empty()) return;
    const float cell = std::max({2.f, (hi.x-lo.x)/508.f, (hi.y-lo.y)/508.f});
    lo -= Vector2(cell,cell);
    const int width = static_cast<int>(std::ceil((hi.x-lo.x)/cell))+2;
    const int height = static_cast<int>(std::ceil((hi.y-lo.y)/cell))+2;
    std::vector<std::vector<float>> layers(width*height);
    // Reuse the cover texture's unused alpha channel for the actual road deck.
    // The lowest opaque shell can be several metres below the receiving asphalt.
    std::vector<float> road_height(width*height, -std::numeric_limits<float>::infinity());
    for (const auto& t : triangles) {
        const auto e = t.b-t.a, f=t.c-t.a;
        const float det=e.x*f.z-e.z*f.x;
        const int x0=static_cast<int>((std::min({t.a.x,t.b.x,t.c.x})-lo.x)/cell);
        const int x1=static_cast<int>((std::max({t.a.x,t.b.x,t.c.x})-lo.x)/cell);
        const int z0=static_cast<int>((std::min({t.a.z,t.b.z,t.c.z})-lo.y)/cell);
        const int z1=static_cast<int>((std::max({t.a.z,t.b.z,t.c.z})-lo.y)/cell);
        for (int z=z0;z<=z1;++z) for (int x=x0;x<=x1;++x) {
            const float dx=lo.x+(x+.5f)*cell-t.a.x, dz=lo.y+(z+.5f)*cell-t.a.z;
            const float u=(dx*f.z-dz*f.x)/det, v=(e.x*dz-e.z*dx)/det;
            if (u>=0 && v>=0 && u+v<=1) {
                const float height = t.a.y+e.y*u+f.y*v;
                layers[z*width+x].push_back(height);
                if (t.road) road_height[z*width+x] = std::max(road_height[z*width+x], height);
            }
        }
    }
    auto image=Image::create_empty(width,height,false,Image::FORMAT_RGBAF);
    std::vector<float> distance(width*height);
    bool covered=false;
    for (int i=0;i<width*height;++i) {
        auto& hits=layers[i];
        std::sort(hits.begin(),hits.end());
        for (size_t j=1;j<hits.size();++j) {
            const float clearance=hits[j]-hits[j-1];
            if (clearance<2.1f || clearance>36.f) continue;
            // Track collision shells, road decks, ceiling linings and the outer
            // terrain can all cross the same column. Include stacked interiors.
            auto top = j;
            while (top + 1 < hits.size() && hits[top+1]-hits[top] <= 36.f) ++top;
            const float road = std::isfinite(road_height[i]) ? road_height[i] : hits[j-1];
            image->set_pixel(i%width,i/width,Color(hits[j-1],hits[top],0,road));
            distance[i]=1000.f;
            covered=true;
            break;
        }
    }
    if (!covered) return;
    // Distance to open air tapers skylight continuously at portals and bridge edges.
    for (int z=1;z<height-1;++z) for (int x=1;x<width-1;++x) {
        const int i=z*width+x;
        distance[i]=std::min({distance[i],distance[i-1]+cell,distance[i-width]+cell});
    }
    for (int z=height-2;z>=1;--z) for (int x=width-2;x>=1;--x) {
        const int i=z*width+x;
        distance[i]=std::min({distance[i],distance[i+1]+cell,distance[i+width]+cell});
        auto interval=image->get_pixel(x,z);
        interval.b=std::clamp(distance[i]/7.f,0.f,1.f);
        image->set_pixel(x,z,interval);
    }
    cover_bounds_={lo.x,lo.y,1.f/(cell*width),1.f/(cell*height)};
    cover_texture_=ImageTexture::create_from_image(image);
    if (weather_lights_) weather_lights_->call("set_mist_cover", cover_texture_, cover_bounds_);
    for (auto& [id,pool] : particle_systems_) bind_track_cover(pool.draw_material);
    for (const auto& [id,mat] : materials_) configure_cloud_shadow(mat);
    for (const auto& [id,entry] : instance_color_materials_) configure_cloud_shadow(entry.material);
    if (enhanced_track_ == "underground" && !station_skylight_) {
        station_skylight_ = bridge_.create_node<Node3D>("StationSkylight");
        station_skylight_->set_script(godot::ResourceLoader::get_singleton()->load(
            "res://station_skylight.gd"));
        station_skylight_->call("initialize", camera_, light_, race_quality_.shafts);
    }
}
} // namespace roadwars
