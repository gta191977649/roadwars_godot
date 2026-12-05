#include "platform/godot/rendering/server_renderer.hpp"
#include "game_src/core/simulation_clock.hpp"
#include "game_src/shader/shader_variant.hpp"
#include "game_src/unresolved/track_render_settings.hpp"
#include "platform/godot/extension/frame_trace.hpp"
#include "platform/godot/rendering/coordinate_conversion.hpp"
#include "shader_sources.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/packed_vector4_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace roadwars {
namespace {
godot::Ref<godot::ShaderMaterial> shader_material(const godot::String& code) {
    godot::Ref<godot::Shader> shader;
    shader.instantiate();
    shader->set_code(code);
    godot::Ref<godot::ShaderMaterial> material;
    material.instantiate();
    material->set_shader(shader);
    return material;
}
// Tile order in vehicle_finishes.png. Stock liveries and damage updates reuse these UVs.
int vehicle_finish_tile(const godot::String& path) {
    if (!path.begins_with("cars/") || !(path.contains("/body/") || path.contains("/paint/")))
        return -1;
    static constexpr std::array names{"16bmw.bmp", "16camaro.bmp", "16corvette.bmp", "16fordgt.bmp",
        "16hummer.bmp", "16jeep.bmp", "16maser.bmp", "16mitsu.bmp",
        "16mustang.bmp", "16porsche.bmp", "16raptor.bmp", "16transam.bmp"};
    const auto name = path.get_file();
    const auto match = std::find(names.begin(), names.end(), name);
    return match == names.end() ? -1 : static_cast<int>(match - names.begin());
}

godot::Transform3D convert(const Transform& input) {
    godot::Transform3D result;
    for (int axis = 0; axis < 3; ++axis) {
        const auto& vector = input.basis[axis];
        result.basis.set_column(axis, {vector.x, vector.y, vector.z});
    }
    result.origin = {input.origin.x, input.origin.y, input.origin.z};
    return result;
}
} // namespace
void ServerRenderer::select_race_pipeline(std::string_view track) {
    activate_interior(nullptr);
    interiors_.erase(0);
    if (weather_lights_) { memdelete(weather_lights_); weather_lights_ = nullptr; }
    if (shaft_overlay_) {
        memdelete(shaft_overlay_);
        shaft_overlay_ = nullptr;
    }
    race_shader_cache_.clear();
    particle_fire_.clear();
    cover_prepared_ = false;
    cover_texture_.unref();
    ground_bounds_ = {};
    ground_segments_.clear();
    ground_cells_.unref();
    ground_lines_.unref();
    ground_wheels_.clear();
    if (tire_contact_image_.is_valid()) {
        tire_contact_image_->fill(godot::Color(0,0,0,0));
        tire_contact_texture_->update(tire_contact_image_);
    }
    if (!enhanced_track_.empty() && environment_.is_valid())
        reset_classic_environment();
    enhanced_track_ = track.empty() ? "" : godot::String::utf8(track.data(), track.size()).to_lower().utf8().get_data();
    race_quality_ = graphics_settings_.enhanced;
    classic_ = {};
    classic_.track = enhanced_track_;
    if (enhanced_track_.empty())
        return;
    if (godot::DisplayServer::get_singleton()->get_name() != "headless") {
        const auto script = godot::ResourceLoader::get_singleton()->load("res://weather_lights.gd");
        if (script.is_valid()) {
            weather_lights_ = bridge_.create_node<godot::Node3D>("WeatherLights");
            weather_lights_->set_script(script);
            weather_lights_->call("initialize", camera_);
        }
    }
    load_classic_profile();
    classic_.enhanced = graphics_settings_.pipeline == GraphicsPipeline::enhanced;
    last_classic_active_ = classic_active();
    configure_atmosphere_ = true;
    if (classic_active())
        server_->viewport_set_anisotropic_filtering_level(viewport_,
            static_cast<godot::RenderingServer::ViewportAnisotropicFiltering>(classic_.filtering));
}

void ServerRenderer::configure_enhanced_lighting(float, bool initialize) {
    if (!initialize)
        return;
    bake_ground_course();
    if ((race_quality_.shafts || vfx_active()) && classic_.sun_disc && !shaft_overlay_)
        create_sun_shafts();
    update_classic_environment();
}

bool ServerRenderer::wants_effect_lights() const {
    return weather_lights_ && uses_particle_volumes() && classic_.lit_particles && classic_.fire_energy > 0;
}
void ServerRenderer::set_effect_lights(std::span<const EffectLight> sources) {
    if (!weather_lights_ || (sources.empty() && particle_fire_.is_empty())) return;
    struct Candidate { godot::Vector3 position; float energy, range, score; godot::Color colour; };
    std::vector<Candidate> candidates;
    for (const auto& src : sources) {
        const auto p = original_coordinates_ ? original_to_godot(src.position) : src.position;
        godot::Vector3 world(p.x,p.y,p.z);
        float dist = camera_pose_.current.origin.distance_squared_to(world);
        if (dist < 100.f*100.f)
            candidates.push_back({world,src.energy*classic_.fire_energy,src.range,src.energy/(4.f+dist),
                {src.colour.x,src.colour.y,src.colour.z}});
    }
    std::stable_sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.score>b.score;});
    godot::PackedVector4Array lights;
    godot::PackedFloat32Array ranges;
    godot::PackedColorArray colours;
    for (const auto& c : candidates) {
        bool nearby=false;
        for (int i=0;i<lights.size();++i) {
            const auto p=lights[i];
            if (godot::Vector3(p.x,p.y,p.z).distance_squared_to(c.position)<4.f) { nearby=true; break; }
        }
        if (nearby) continue;
        lights.push_back({c.position.x,c.position.y,c.position.z,c.energy});
        ranges.push_back(c.range);
        colours.push_back(c.colour);
        if (lights.size() >= (race_quality_.shadows == 2 ? 8 : 4)) break;
    }
    if (lights.is_empty() && particle_fire_.is_empty()) return;
    particle_fire_=lights;
    weather_lights_->call("set_fire", lights, ranges, colours);

}

void ServerRenderer::create_sun_shafts() {
    // Reverse-Z sky samples mask both the disk and the radial scattering behind opaque geometry.
    const auto material = shader_material((std::string(R"(shader_type spatial;
render_mode unshaded, blend_add, cull_disabled, depth_draw_never, depth_test_disabled, fog_disabled;
uniform sampler2D depth_tex : hint_depth_texture, repeat_disable, filter_nearest;
uniform vec3 sun_dir;
uniform vec3 sun_color : source_color;
uniform float intensity;
uniform float glare;
uniform float lens;
uniform sampler2D light_history : filter_nearest, repeat_disable;
uniform bool history_ready;
uniform float sun_aperture = 1.0;
)" ) + std::string(shaders::clouds) + R"(
void vertex() { POSITION=vec4(VERTEX.xy,1.0,1.0); }
void fragment() {
    vec4 projected=PROJECTION_MATRIX * vec4(mat3(VIEW_MATRIX)*sun_dir,0.0);
    vec2 light_uv=projected.xy/max(projected.w,0.001)*vec2(0.5,-0.5)+0.5;
    vec2 delta=light_uv-SCREEN_UV;
    float radius=length(delta*vec2(VIEWPORT_SIZE.x/VIEWPORT_SIZE.y,1.0));
    float strength=0.0;
    if(projected.w>0.0 && (radius<0.44 || lens>0.0) && all(greaterThan(light_uv,vec2(0.0))) && all(lessThan(light_uv,vec2(1.0)))) {
        vec2 tap=2.0/VIEWPORT_SIZE;
        float disk=0.0;
        for(int j=0;j<9;j++) {
            vec2 offset=vec2(float(j%3-1),float(j/3-1))*tap;
            disk+=step(textureLod(depth_tex,light_uv+offset,0.0).r,.000001)/9.0;
        }
        if(history_ready) disk=min(disk,texelFetch(light_history,ivec2(0),0).r);
        disk*=sun_aperture;
        disk*=1.0-cloud_opacity(INV_VIEW_MATRIX[3].xyz,sun_dir,TIME);
        if (intensity>0.0) for(int i=1;i<=12;i++) {
            vec2 uv=SCREEN_UV+delta*(float(i)/13.0);
            strength+=step(textureLod(depth_tex,uv,0.0).r,0.000001);
        }
        vec2 ghost=0.5+(0.5-light_uv)*0.36;
        float ghost_r=length((SCREEN_UV-ghost)*vec2(VIEWPORT_SIZE.x/VIEWPORT_SIZE.y,1.0));
        strength=disk*(intensity*strength*(1.0-smoothstep(0.01,0.44,radius))*exp(-8.0*radius)/12.0
            +glare*exp(-23.0*radius)+lens*exp(-50.0*ghost_r));
    }
    ALBEDO=sun_color; ALPHA=strength;
})").c_str());
    material->set_shader_parameter("sun_dir",light_->get_transform().basis.get_column(2).normalized());
    material->set_shader_parameter("sun_color",light_->get_color());
    material->set_shader_parameter("intensity",race_quality_.shafts==2 ? .12f : .075f);
    godot::Array arrays;
    arrays.resize(godot::Mesh::ARRAY_MAX);
    godot::PackedVector3Array vertices;
    for (const godot::Vector3 p : {godot::Vector3(-1,-1,0),godot::Vector3(3,-1,0),godot::Vector3(-1,3,0)})
        vertices.push_back(p);
    arrays[godot::Mesh::ARRAY_VERTEX]=vertices;
    godot::Ref<godot::ArrayMesh> mesh;
    mesh.instantiate();
    mesh->add_surface_from_arrays(godot::Mesh::PRIMITIVE_TRIANGLES,arrays);
    mesh->surface_set_material(0,material);
    shaft_overlay_=bridge_.create_node<godot::MeshInstance3D>("SunShafts",camera_);
    shaft_overlay_->set_position({0,0,-3});
    shaft_overlay_->set_cast_shadows_setting(godot::GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
    shaft_overlay_->set_mesh(mesh);
}

std::string ServerRenderer::filtered_surface_code(const std::string& source) const {
    auto code = source;
    const bool anisotropic = classic_active() ? classic_.filtering > 0 :
        graphics_settings_.texture_filtering != TextureFiltering::linear;
    const std::string filter = !anisotropic
        ? (classic_active() ? "filter_linear_mipmap" : "filter_linear") : "filter_linear_mipmap_anisotropic";
    // Keep the original chrome lookup linear; filtering applies to world paint/base textures.
    for (const auto* sampler : {"diffuse_map : source_color, ", "chrome_base_map : "}) {
        const std::string needle = std::string(sampler) + "filter_linear";
        const auto offset = code.find(needle);
        if (offset != std::string::npos)
            code.replace(offset, needle.size(), std::string(sampler) + filter);
    }
    return code;
}
godot::Ref<godot::Shader> ServerRenderer::compiled_surface_shader(const std::string& source) {
    const auto code = filtered_surface_code(source);
    if (!enhanced_track_.empty()) {
        const auto cached = race_shader_cache_.find(code);
        if (cached != race_shader_cache_.end())
            return cached->second;
    }
    godot::Ref<godot::Shader> shader;
    shader.instantiate();
    shader->set_code(godot::String(code.c_str()));
    if (!enhanced_track_.empty())
        race_shader_cache_.emplace(code, shader);
    return shader;
}

void ServerRenderer::bind_vehicle_finish(const godot::Ref<godot::ShaderMaterial>& surface,
                                         const MaterialSettings& settings) {
    const auto tile = vehicle_finish_tile(godot::String::utf8(settings.texture_name.c_str()).to_lower());
    if (tile >= 0) {
        if (vehicle_finishes_.is_null())
            vehicle_finishes_ = godot::ResourceLoader::get_singleton()->load("res://vehicle_finishes.png");
        surface->set_shader_parameter("vehicle_finishes", vehicle_finishes_);
        surface->set_shader_parameter("finish_tile", godot::Vector2(tile % 4, tile / 4));
    }
}
void ServerRenderer::refresh_surface_shaders() {
    for (const auto& [id, code] : material_shader_sources_) {
        const auto& surface = materials_.at(id);
        surface->set_shader(compiled_surface_shader(code));
        if (classic_active())
            bind_vehicle_finish(surface, surface_settings_.at(id));
    }
    for (const auto& [id, entry] : instance_color_materials_) {
        entry.material->set_shader(materials_.at(entry.source)->get_shader());
        if (classic_active())
            bind_vehicle_finish(entry.material, surface_settings_.at(entry.source));
    }
}

bool ServerRenderer::test_graphics_quality() {
    auto* server = godot::RenderingServer::get_singleton();
    auto* viewport = memnew(godot::SubViewport);
    bool valid = true;
    {
        ServerRenderer fixture(*viewport);
        std::vector<std::byte> pixels(16 * 8 * 4, std::byte{127});
        const auto texture = fixture.upload_texture(16, 8, pixels);
        MaterialSettings material;
        material.chrome_map = texture;
        const auto handle = fixture.create_material(texture, material);
        const auto world = fixture.world_textures_.at(texture.value);
        for (const auto quality :
             {TextureQuality::low, TextureQuality::medium, TextureQuality::high}) {
            GraphicsSettings settings;
            settings.texture_quality = quality;
            settings.texture_filtering = TextureFiltering::anisotropic_8x;
            settings.aa = AntiAliasing::msaa_4x;
            settings.render_scale = .75f;
            valid &= fixture.apply_graphics_quality(settings) == Result::ok;
            valid &= fixture.world_textures_.at(texture.value) == world;
            const auto original = fixture.texture_sources_.at(texture.value);
            valid &= original->get_width() == 16 && original->get_height() == 8;
            const auto code = fixture.filtered_surface_code(
                fixture.material_shader_sources_.at(handle.value));
            valid &= code.find("chrome_base_map : filter_linear_mipmap_anisotropic") !=
                     std::string::npos;
            valid &= code.find("chrome_map : filter_linear, repeat_enable") != std::string::npos;
            if (godot::DisplayServer::get_singleton()->get_name() != "headless") {
                const auto gpu = world->get_image();
                const int divisor = quality == TextureQuality::low ? 4
                    : quality == TextureQuality::medium ? 2 : 1;
                valid &= gpu.is_valid() && gpu->get_width() == 16 / divisor &&
                         gpu->get_height() == 8 / divisor && gpu->has_mipmaps();
            }
        }
        valid &= fixture.update_texture(texture, 16, 8, pixels) == Result::ok;
        const std::array<Vec3, 3> positions{{{-1, 0, 0}, {1, 0, 0}, {0, 1, 0}}};
        const std::array<Vec3, 3> normals{{{0, 0, 1}, {0, 0, 1}, {0, 0, 1}}};
        const std::array<std::array<float, 2>, 3> uv{{{0, 0}, {1, 0}, {0, 1}}};
        const std::array<std::uint32_t, 3> indices{0, 1, 2};
        const auto mesh = fixture.upload_surface(positions, uv, indices, handle, normals, {});
        const auto first = fixture.create_instance(mesh), second = fixture.create_instance(mesh);
        valid &= fixture.set_instance_vertex_color(first, 0xffff0000) == Result::ok;
        valid &= fixture.set_instance_vertex_color(second, 0xff0000ff) == Result::ok;
        if (godot::DisplayServer::get_singleton()->get_name() != "headless") {
            const auto red = fixture.instance_color_materials_.at(first.value).material;
            const auto blue = fixture.instance_color_materials_.at(second.value).material;
            valid &= red != blue;
            const godot::Vector4 a = server->material_get_param(red->get_rid(), "original_vertex_override");
            const godot::Vector4 b = server->material_get_param(blue->get_rid(), "original_vertex_override");
            valid &= a.x == 1 && a.z == 0 && b.x == 0 && b.z == 1;
        }
        fixture.destroy_instance(first);
        valid &= fixture.instance_color_materials_.size() == 1;
        valid &= fixture.set_instance_mesh(second, mesh) == Result::ok;
        valid &= fixture.instance_color_materials_.empty();
        fixture.destroy_instance(second);
        fixture.destroy_mesh(mesh);
        fixture.destroy_material(handle);
        fixture.destroy_texture(texture);
        valid &= fixture.world_textures_.empty() && fixture.texture_sources_.empty();
    }
    memdelete(viewport);
    return valid;
}
void ServerRenderer::refresh_world_texture(std::uint64_t texture) {
    const auto source = textures_.find(texture);
    const auto target = world_textures_.find(texture);
    if (source == textures_.end() || target == world_textures_.end())
        return;
    // Retain full-resolution canvas textures and regenerate only their world-only counterpart.
    const auto original = texture_sources_.at(texture);
    auto image = godot::Image::create_from_data(original->get_width(), original->get_height(),
        false, godot::Image::FORMAT_RGBA8, original->get_data());
    if (image.is_null())
        throw std::runtime_error("Cannot read source texture for graphics quality");
    const int divisor = graphics_settings_.texture_quality == TextureQuality::low ? 4
        : graphics_settings_.texture_quality == TextureQuality::medium ? 2 : 1;
    if (divisor != 1)
        image->resize(std::max(1, image->get_width() / divisor),
                      std::max(1, image->get_height() / divisor), godot::Image::INTERPOLATE_LANCZOS);
    if (image->generate_mipmaps() != godot::OK)
        throw std::runtime_error("Cannot generate world texture mipmaps");
    target->second->set_image(image);
}
godot::Ref<godot::ImageTexture> ServerRenderer::world_texture(TextureHandle texture) {
    auto found = world_textures_.find(texture.value);
    if (found != world_textures_.end())
        return found->second;
    const auto image = texture_sources_.at(texture.value);
    if (image.is_null())
        throw std::runtime_error("Cannot read world texture source");
    const auto resource = godot::ImageTexture::create_from_image(image);
    world_textures_.emplace(texture.value, resource);
    refresh_world_texture(texture.value);
    return resource;
}
Result ServerRenderer::apply_graphics_quality(const GraphicsSettings& settings) {
    if (!std::isfinite(settings.render_scale) || settings.render_scale < .5f ||
        settings.render_scale > 1.f ||
        static_cast<unsigned>(settings.aa) > static_cast<unsigned>(AntiAliasing::msaa_8x) ||
        static_cast<unsigned>(settings.texture_quality) > static_cast<unsigned>(TextureQuality::low) ||
        static_cast<unsigned>(settings.texture_filtering) >
            static_cast<unsigned>(TextureFiltering::anisotropic_16x))
        return Result::invalid_argument;
    using RS = godot::RenderingServer;
    auto msaa = RS::VIEWPORT_MSAA_DISABLED;
    switch (settings.aa) {
    case AntiAliasing::msaa_2x: msaa = RS::VIEWPORT_MSAA_2X; break;
    case AntiAliasing::msaa_4x: msaa = RS::VIEWPORT_MSAA_4X; break;
    case AntiAliasing::msaa_8x: msaa = RS::VIEWPORT_MSAA_8X; break;
    default: break;
    }
    server_->viewport_set_msaa_3d(viewport_, msaa);
    if (server_->get_current_rendering_method() == "forward_plus")
        server_->viewport_set_use_taa(viewport_, false);
    server_->viewport_set_screen_space_aa(viewport_, settings.aa == AntiAliasing::fxaa
        ? RS::VIEWPORT_SCREEN_SPACE_AA_FXAA : RS::VIEWPORT_SCREEN_SPACE_AA_DISABLED);
    server_->viewport_set_scaling_3d_mode(viewport_, RS::VIEWPORT_SCALING_3D_MODE_BILINEAR);
    server_->viewport_set_scaling_3d_scale(viewport_, settings.render_scale);
    server_->viewport_set_anisotropic_filtering_level(viewport_,
        static_cast<RS::ViewportAnisotropicFiltering>(settings.texture_filtering));
    const bool textures_changed = settings.texture_quality != graphics_settings_.texture_quality;
    const bool filters_changed = settings.texture_filtering != graphics_settings_.texture_filtering;
    graphics_settings_ = settings;
    if (textures_changed)
        for (const auto& [id, rid] : world_textures_)
            refresh_world_texture(id);
    if (filters_changed)
        refresh_surface_shaders();
    return Result::ok;
}
ServerRenderer::ServerRenderer(godot::Node& host, bool original_coordinates)
    : bridge_(host), server_(godot::RenderingServer::get_singleton()),
      original_coordinates_(original_coordinates) {
    auto* viewport = godot::Object::cast_to<godot::Viewport>(&host);
    viewport_ = (viewport ? viewport : host.get_viewport())->get_viewport_rid();
    camera_ = bridge_.create_node<godot::Camera3D>("Camera");
    camera_->set_current(true);
    material_ = shader_material("shader_type spatial; render_mode unshaded, cull_disabled; "
                                "void fragment() { ALBEDO = vec3(0.15, 0.8, 0.55); }");
}
void ServerRenderer::set_instance_visible(InstanceHandle handle, bool visible) {
    if (const auto found = instances_.find(handle.value); found != instances_.end()) {
        auto& model = bridge_.model(handle);
        model.visible = visible;
        found->second->set_visible(model.visible && !model.camera_hidden);
    }
}
void ServerRenderer::set_instance_camera_hidden(InstanceHandle handle, bool hidden) {
    if (const auto found = instances_.find(handle.value); found != instances_.end()) {
        auto& model = bridge_.model(handle);
        model.camera_hidden = hidden;
        found->second->set_visible(model.visible && !model.camera_hidden);
    }
}
ServerRenderer::~ServerRenderer() {
    activate_interior(nullptr);
    if (weather_lights_) { memdelete(weather_lights_); weather_lights_ = nullptr; }
    while (!particle_systems_.empty())
        destroy_particles({particle_systems_.begin()->first});
    while (!instances_.empty())
        destroy_instance({instances_.begin()->first});
    meshes_.clear();
    materials_.clear();
    clear_sky();

}
Result ServerRenderer::draw_hud(std::span<const HudQuad> quads) {
    if (!hud_canvas_) {
        if (quads.empty())
            return Result::ok;
        hud_canvas_ = bridge_.create_node<godot::CanvasLayer>("Frontend");
        hud_canvas_->set_layer(10);
        hud_control_ = bridge_.create_node<CanvasDrawList>("Quads", hud_canvas_);
        hud_control_->set_texture_filter(godot::CanvasItem::TEXTURE_FILTER_NEAREST);
        resize_hud(hud_width_, hud_height_);
    }
    hud_control_->clear();
    aspect_hud_pixels_.clear();
    for (const auto& quad : quads) {
        const auto texture = textures_.find(quad.texture.value);
        if (texture == textures_.end())
            return Result::invalid_argument;
        godot::PackedVector2Array points, uv;
        godot::PackedColorArray colors;
        godot::PackedInt32Array indices;
        for (int i : {0, 1, 2, 2, 3, 0})
            indices.push_back(i);
        std::array<godot::Vector2, 4> pixels;
        for (int i = 0; i < 4; ++i) {
            float x = quad.positions[i][0], y = quad.positions[i][1];
            if (quad.preserve_aspect) {
                const float scale = std::min(hud_width_ / 640, hud_height_ / 480);
                x = (x * scale + (hud_width_ - 640 * scale) / 2) * 640 / hud_width_;
                y = (y * scale + hud_height_ - 480 * scale) * 480 / hud_height_;
            }
            pixels[i] = {x * hud_width_ / 640, y * hud_height_ / 480};
            points.push_back({x, y});
            uv.push_back({quad.uv[i][0], quad.uv[i][1]});
            const auto& c = quad.colors[i];
            colors.push_back({c[0], c[1], c[2], c[3]});
        }
        if (quad.preserve_aspect)
            aspect_hud_pixels_.push_back(pixels);
        hud_control_->append(indices, points, colors, uv, texture->second);
    }
    return Result::ok;
}
void ServerRenderer::resize_hud(float width, float height) {
    if (width > 0 && height > 0) {
        hud_width_ = width;
        hud_height_ = height;
    }
    if (!hud_canvas_ || width <= 0 || height <= 0)
        return;
    godot::Transform2D transform;
    transform[0] = {width / 640, 0};
    transform[1] = {0, height / 480};
    hud_canvas_->set_transform(transform);
}
void ServerRenderer::set_hud_visible(bool visible) {
    if (hud_control_)
        hud_control_->set_visible(visible);
}
MeshHandle ServerRenderer::upload_mesh(std::span<const Vec3> vertices,
                                       std::span<const std::uint32_t> indices) {
    if (vertices.empty() || indices.empty() || indices.size() % 3 != 0)
        return {};
    for (auto index : indices)
        if (index >= vertices.size())
            return {};
    godot::PackedVector3Array positions;
    for (const auto& v : vertices)
        positions.push_back({v.x, v.y, v.z});
    godot::PackedInt32Array triangles;
    for (auto index : indices)
        triangles.push_back(static_cast<std::int32_t>(index));
    godot::Array arrays;
    arrays.resize(godot::RenderingServer::ARRAY_MAX);
    arrays[godot::RenderingServer::ARRAY_VERTEX] = positions;
    arrays[godot::RenderingServer::ARRAY_INDEX] = triangles;
    trace_resource(FrameResource::mesh);
    godot::Ref<godot::ArrayMesh> geometry;
    geometry.instantiate();
    geometry->add_surface_from_arrays(godot::Mesh::PRIMITIVE_TRIANGLES, arrays);
    geometry->surface_set_material(0, material_);
    const auto id = next_handle_++;
    meshes_.emplace(id, geometry);
    return {id};
}
InstanceHandle ServerRenderer::create_instance(MeshHandle mesh) {
    auto found = meshes_.find(mesh.value);
    if (found == meshes_.end())
        return {};
    trace_resource(FrameResource::instance);
    const auto id = next_handle_++;
    const auto* parent = bridge_.model_parent();
    const auto& model = bridge_.create({id}, mesh, parent ? parent->get_instance_id() : 0);
    auto* node = bridge_.create_node<godot::MeshInstance3D>(
        "Mesh_" + godot::String::num_uint64(id), bridge_.model_parent());
    node->set_mesh(meshes_.at(model.mesh.value));
    if (parent && !enhanced_track_.empty()) {
        const auto name = godot::String(parent->get_name()).to_lower();
        const auto part = mesh_materials_.find(mesh.value);
        if (part != mesh_materials_.end() &&
            surface_settings_.at(part->second).texture_name.find("/Tires/") != std::string::npos)
            ground_wheels_.insert(id);
        if (weather_lights_ && name.contains("headlite") && part != mesh_materials_.end() &&
            surface_settings_.at(part->second).texture_name.starts_with("Cars/"))
            weather_lights_->call("add_emitter", node);
    }
    instances_.emplace(id, node);
    return {id};
}
Result ServerRenderer::update_instance(InstanceHandle instance, const Transform& transform) {
    auto found = instances_.find(instance.value);
    if (found == instances_.end())
        return Result::not_found;
    bridge_.stage(instance, transform);
    if (!interpolation_enabled_ || static_instances_.contains(instance.value))
        publish_entity_frame();
    return Result::ok;
}
void ServerRenderer::publish_entity_frame() {
    if (!bridge_.has_pending())
        return;
    bridge_.publish();
    const auto& frame = bridge_.current();
    for (const auto& [id, transform] : frame.transforms)
        apply_pose(id, transform);
    if (frame.camera)
        apply_camera(frame.camera->transform, frame.camera->vertical_fov);
}
void ServerRenderer::apply_pose(InstanceHandle instance, const Transform& transform) {
    const auto pose = convert(original_coordinates_ ? original_object_to_godot(transform) : transform);
    if (!static_instances_.contains(instance.value)) {
        const auto cached =
            instance_poses_.try_emplace(instance.value, PoseHistory{pose, pose, {}}).first;
        cached->second.current = pose;
    }
    // Live simulation only records snapshots. Submit one coherent interpolated
    // world/camera in present_interpolated(), never raw catch-up poses.
    if (!interpolation_enabled_ || static_instances_.contains(instance.value)) {
        if (auto cached = instance_poses_.find(instance.value); cached != instance_poses_.end())
            cached->second.presented = pose;
        instances_.at(instance.value)->set_transform(pose);
    }
}
Result ServerRenderer::set_instance_mesh(InstanceHandle instance, MeshHandle mesh) {
    const auto target = instances_.find(instance.value);
    const auto source = meshes_.find(mesh.value);
    if (target == instances_.end() || source == meshes_.end())
        return Result::not_found;
    target->second->set_mesh(source->second);
    if (weather_lights_) weather_lights_->call("mesh_changed", target->second);
    bridge_.model(instance).mesh = mesh;
    if (const auto color = instance_color_materials_.find(instance.value);
        color != instance_color_materials_.end()) {
        target->second->set_material_override({});
        instance_color_materials_.erase(color);
    }
    return Result::ok;
}
Result ServerRenderer::update_texture(TextureHandle texture, std::uint32_t width,
                                      std::uint32_t height, std::span<const std::byte> rgba) {
    const auto target = textures_.find(texture.value);
    if (target == textures_.end())
        return Result::not_found;
    if (!width || !height || rgba.size() != static_cast<std::size_t>(width) * height * 4)
        return Result::invalid_argument;
    godot::PackedByteArray pixels;
    pixels.resize(static_cast<std::int64_t>(rgba.size()));
    std::memcpy(pixels.ptrw(), rgba.data(), rgba.size());
    const auto image =
        godot::Image::create_from_data(width, height, false, godot::Image::FORMAT_RGBA8, pixels);
    target->second->update(image);
    interior_texture_keys_.erase(texture.value);
    texture_sources_[texture.value] = image;
    if (world_textures_.contains(texture.value))
        refresh_world_texture(texture.value);
    return Result::ok;
}
Result ServerRenderer::prewarm_instance_color(InstanceHandle instance) {
    const auto found = instances_.find(instance.value);
    if (found == instances_.end())
        return Result::not_found;
    auto override = instance_color_materials_.find(instance.value);
    if (override == instance_color_materials_.end()) {
        const auto source = mesh_materials_.find(bridge_.model(instance).mesh.value);
        if (source == mesh_materials_.end() || !materials_.contains(source->second))
            return Result::not_found;
        // Static world instances must not consume the Compatibility renderer's
        // limited global instance-uniform buffer. Only recolored effects own a copy.
        godot::Ref<godot::ShaderMaterial> material;
        material.instantiate();
        trace_resource(FrameResource::material);
        const auto shader = materials_.at(source->second)->get_shader();
        material->set_shader(shader);
        const auto parameters = server_->get_shader_parameter_list(shader->get_rid());
        for (int i = 0; i < parameters.size(); ++i) {
            const godot::Dictionary parameter = parameters[i];
            const godot::StringName name = parameter["name"];
            const auto value = materials_.at(source->second)->get_shader_parameter(name);
            if (value.get_type() != godot::Variant::NIL)
                material->set_shader_parameter(name, value);
        }
        override = instance_color_materials_.emplace(
            instance.value, ColorMaterial{material, source->second}).first;
        found->second->set_material_override(material);
    }
    return Result::ok;
}
Result ServerRenderer::set_instance_vertex_color(InstanceHandle instance, std::uint32_t color) {
    const auto result = prewarm_instance_color(instance);
    if (result != Result::ok)
        return result;
    server_->material_set_param(
        instance_color_materials_.at(instance.value).material->get_rid(), "original_vertex_override",
        godot::Vector4(((color >> 16) & 255) / 255.f, ((color >> 8) & 255) / 255.f,
                       (color & 255) / 255.f, ((color >> 24) & 255) / 255.f));
    return Result::ok;
}
void ServerRenderer::set_track_shadow_casting(InstanceHandle instance, bool enhanced) {
    const auto part=mesh_materials_.find(bridge_.model(instance).mesh.value);
    if (part==mesh_materials_.end()) return;
    const auto& s=surface_settings_.at(part->second);
    if (s.texture_name.starts_with("Tracks/") && s.depth_test && !s.billboard_y &&
        (s.alpha_mode==AlphaMode::opaque || s.opaque_alpha_only))
        instances_.at(instance.value)->set_cast_shadows_setting(enhanced
            ? godot::GeometryInstance3D::SHADOW_CASTING_SETTING_DOUBLE_SIDED
            : godot::GeometryInstance3D::SHADOW_CASTING_SETTING_ON);
}
void ServerRenderer::set_instance_static(InstanceHandle instance, bool is_static) {
    if (is_static) {
        if (classic_active()) set_track_shadow_casting(instance,true);
        static_instances_.insert(instance.value);
        instance_poses_.erase(instance.value);
    } else
        static_instances_.erase(instance.value);
}
void ServerRenderer::reset_instance_interpolation(InstanceHandle instance) {
    publish_entity_frame();
    const auto found = instance_poses_.find(instance.value);
    if (found != instance_poses_.end())
        found->second.previous = found->second.current;
}
void ServerRenderer::destroy_instance(InstanceHandle instance) {
    if (auto room = interiors_.find(instance.value); room != interiors_.end()) {
        if (active_interior_ == &room->second) activate_interior(nullptr);
        interiors_.erase(room);
    }
    ground_wheels_.erase(instance.value);
    bridge_.retire(instance);
    static_instances_.erase(instance.value);
    instance_poses_.erase(instance.value);
    auto found = instances_.find(instance.value);
    if (found != instances_.end()) {
        if (weather_lights_) weather_lights_->call("remove_emitter", found->second);
        bridge_.retire_mesh(found->second);
        instances_.erase(found);
    }
    if (const auto color = instance_color_materials_.find(instance.value);
        color != instance_color_materials_.end()) {
        instance_color_materials_.erase(color);
    }
}
void ServerRenderer::destroy_mesh(MeshHandle mesh) {
    interior_mesh_keys_.erase(mesh.value);
    mesh_materials_.erase(mesh.value);
    auto found = meshes_.find(mesh.value);
    if (found != meshes_.end()) {
        meshes_.erase(found);
    }
}
void ServerRenderer::update_camera(const Transform& transform, float fov) {
    bridge_.stage_camera(transform, fov);
    if (!interpolation_enabled_)
        publish_entity_frame();
}
// Contact patches follow the visible wheel LOD, including replays and interpolated poses.
void ServerRenderer::update_ground_contacts(const godot::Vector3& eye) {
    using namespace godot;
    if (!classic_active() || classic_.ground_contact <= 0 || tire_contact_image_.is_null()) return;
    std::vector<std::pair<float, Color>> patches;
    for (const auto id : ground_wheels_) {
        const auto* mesh = instances_.at(id);
        if (!mesh->is_visible_in_tree()) continue;
        const auto transform = mesh->get_global_transform();
        const auto bounds = mesh->get_aabb();
        const auto centre = transform.xform(bounds.get_center());
        const float distance = centre.distance_squared_to(eye);
        if (distance > 32.f * 32.f) continue;
        // The axle is local X. The cylindrical envelope stays stable as the tire spins.
        const auto half = bounds.size * .5f;
        const auto up = transform.basis[1];
        const float height = std::abs(up.x) * half.x + std::hypot(up.y*half.y, up.z*half.z);
        const float radius = std::clamp(height * 1.28f, .18f, .75f);
        patches.emplace_back(distance, Color(centre.x, centre.y-height, centre.z, radius));
    }
    std::sort(patches.begin(), patches.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::array<Color, 8> slots;
    slots.fill(Color(0, 0, 0, 0));
    size_t count = 0;
    for (const auto& [distance, patch] : patches) {
        const auto same_wheel = [&](const Color& p) {
            return Vector3(p.r, p.g, p.b).distance_squared_to({patch.r, patch.g, patch.b}) < .20f;
        };
        if (std::any_of(slots.begin(), slots.begin()+count, same_wheel)) continue;
        slots[count++] = patch;
        if (count == slots.size()) break;
    }
    bool changed = false;
    for (size_t i = 0; i < slots.size(); ++i) {
        if (slots[i] == tire_contact_image_->get_pixel(i, 0)) continue;
        tire_contact_image_->set_pixel(i, 0, slots[i]);
        changed = true;
    }
    if (changed) tire_contact_texture_->update(tire_contact_image_);
}

void ServerRenderer::sync_preview_camera_lights() {
    if (!camera_) return;
    const auto eye = camera_->get_global_position();
    update_ground_contacts(eye);
    if (active_interior_) position_interior_lamps(eye);
}
void ServerRenderer::apply_camera(const Transform& transform, float fov) {
    if (classic_active() && !cover_prepared_ && sky_.is_valid() && !static_instances_.empty())
        prepare_track_cover();
    camera_fov_ = fov;
    camera_pose_.current =
        convert(original_coordinates_ ? original_camera_to_godot(transform) : transform);
    if (active_interior_) position_interior_lamps(camera_pose_.current.origin);
    if (!interpolation_enabled_) {
        update_ground_contacts(camera_pose_.current.origin);
        camera_pose_.presented = camera_pose_.current;
        presented_camera_fov_ = fov;
        camera_->set_transform(camera_pose_.presented);
        camera_->set_perspective(
            fov, original_coordinates_ ? (first_person_ ? .1f : scene_settings_.near_distance) : 0.05f,
            original_coordinates_ ? scene_settings_.far_distance : 2000.0f);
    }
}
// Native test fixture: exercise the actual submission path at a known high speed,
// independently of track contacts, the recovered camera, or a GPU readback.
bool ServerRenderer::test_interpolation_history() {
    auto* server = godot::RenderingServer::get_singleton();
    auto* viewport = memnew(godot::SubViewport);
    bool valid = true;
    try {
        ServerRenderer fixture(*viewport);
        const std::array<Vec3, 3> vertices{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}};
        const std::array<std::uint32_t, 3> indices{0, 1, 2};
        const auto mesh = fixture.upload_mesh(vertices, indices);
        const auto body = fixture.create_instance(mesh);
        const auto wheel = fixture.create_instance(mesh);
        for (const int fps : {10, 15, 30, 59, 60, 75, 119, 120, 144, 165, 240}) {
            fixture.set_interpolation_enabled(false);
            Transform pose, mirrored;
            mirrored.basis[0].x = -1;
            fixture.update_instance(body, pose);
            fixture.update_instance(wheel, mirrored);
            auto camera = pose;
            camera.origin.z = -6;
            fixture.update_camera(camera, 50);
            fixture.set_interpolation_enabled(true);
            SimulationClock clock;
            for (int frame = 0; frame < fps * 2; ++frame) {
                const auto last_body = fixture.instance_poses_.at(body.value).presented;
                const auto last_camera = fixture.camera_pose_.presented;
                valid &= clock.advance(1.0 / fps, {}, [&](float, const InputState&) {
                    fixture.begin_simulation_tick();
                    pose.origin.z = static_cast<float>((clock.ticks() + 1) * 2);
                    mirrored.origin.z = pose.origin.z;
                    camera.origin.z = pose.origin.z - 6;
                    fixture.update_instance(body, pose);
                    fixture.update_instance(wheel, mirrored);
                    fixture.update_camera(camera, 50);
                    return Result::ok;
                }) == Result::ok;
                valid &= fixture.instance_poses_.at(body.value).presented == last_body;
                valid &= fixture.camera_pose_.presented == last_camera;
                fixture.present_interpolated(clock.interpolation_alpha());
                const auto position = static_cast<float>(
                    clock.ticks() == 0 ? 0 : (clock.ticks() - 1 + clock.interpolation_alpha()) * 2);
                valid &= std::abs(fixture.instance_poses_.at(body.value).presented.origin.z -
                                  position) < .0001f;
                valid &=
                    std::abs(fixture.camera_pose_.presented.origin.z - (position - 6)) < .0001f;
                valid &= fixture.instance_poses_.at(wheel.value).presented.basis.determinant() < 0;
            }
            // Stop updating after an in-between presentation: the final pose must settle.
            fixture.present_interpolated(.25);
            fixture.begin_simulation_tick();
            fixture.present_interpolated(0);
            valid &= fixture.instance_poses_.at(body.value).presented ==
                     fixture.instance_poses_.at(body.value).current;
            {
                PresentationCounters counters{};
                auto* previous = active_presentation_counters;
                active_presentation_counters = &counters;
                fixture.present_interpolated(.5);
                active_presentation_counters = previous;
                valid &= counters[static_cast<std::size_t>(PresentationMetric::transform_submissions)] == 0;
                valid &= counters[static_cast<std::size_t>(PresentationMetric::transform_skips)] == 2;
            }
            // Reset/teleport must snap at every render fraction.
            pose.origin.z = -100;
            fixture.update_instance(body, pose);
            fixture.reset_instance_interpolation(body);
            fixture.present_interpolated(.25);
            valid &= fixture.instance_poses_.at(body.value).presented.origin.z == -100;
            valid &= fixture.instance_poses_.at(wheel.value).presented.origin.z == 240;
            // Camera cuts and projection interpolation must not reset world histories.
            fixture.begin_simulation_tick();
            pose.origin.z = -98;
            fixture.update_instance(body, pose);
            camera.origin.z = 1000;
            fixture.update_camera(camera, 70);
            fixture.present_interpolated(.25);
            valid &= std::abs(fixture.presented_camera_fov_ - 55) < .0001f;
            fixture.reset_camera_interpolation();
            fixture.present_interpolated(.25);
            valid &= fixture.camera_pose_.presented.origin.z == 1000;
            valid &= std::abs(fixture.instance_poses_.at(body.value).presented.origin.z + 99.5f) <
                     .0001f;
        }
        fixture.destroy_instance(wheel);
        fixture.destroy_instance(body);
        fixture.destroy_mesh(mesh);
        const std::array<std::byte, 4> white{std::byte{255}, std::byte{255}, std::byte{255},
                                             std::byte{255}};
        const auto texture = fixture.upload_texture(1, 1, white);
        const auto material = fixture.create_material(texture, MaterialSettings{});
        fixture.prewarm_particles(15, material, false, false);
        fixture.prewarm_particles(15, material, false, false);
        const auto reserved_count = fixture.particle_systems_.size();
        const auto first = fixture.create_particles(15, material);
        const auto second = fixture.create_particles(15, material);
        valid &= reserved_count == 2 && fixture.particle_systems_.size() == reserved_count &&
                 fixture.particle_warmups_.empty() && first.value != second.value;
        const auto& a = fixture.particle_systems_.at(first.value);
        const auto& b = fixture.particle_systems_.at(second.value);
        const bool native = godot::DisplayServer::get_singleton()->get_name() != "headless";
        if (native) {
            valid &= a.process_material->get_shader() == b.process_material->get_shader() &&
                     a.draw_material->get_shader() == b.draw_material->get_shader();
            valid &= a.process_material != b.process_material && a.draw_material != b.draw_material;
        }
        std::array<ParticleDrawState, 15> red{}, blue{};
        red[0] = {{1, 0, 0}, 1, 0xffff0000, 0, true};
        blue[0] = {{2, 0, 0}, 1, 0xff0000ff, 0, true};
        valid &= fixture.update_particles(first, red) == Result::ok;
        valid &= fixture.update_particles(second, blue) == Result::ok;
        const godot::PackedVector4Array first_positions =
            server->material_get_param(a.process_material->get_rid(), "slot_position");
        const godot::PackedVector4Array second_positions =
            server->material_get_param(b.process_material->get_rid(), "slot_position");
        // The headless dummy renderer does not retain material parameter arrays.
        // Exercise uniform isolation on the native renderer, without indexing
        // unavailable readbacks in the dependency-free timing smoke.
        if (native)
            valid &= first_positions.size() == 15 && second_positions.size() == 15 &&
                     first_positions[0].x == 1 && second_positions[0].x == 2;
        std::array<ParticleDrawState, 15> retired{};
        valid &= fixture.update_particles(second, retired) == Result::ok;
        valid &= !b.has_active_particles;
        if (native) {
            const godot::PackedVector4Array cleared =
                server->material_get_param(b.process_material->get_rid(), "slot_color");
            valid &= cleared.size() == 15 && cleared[0].w == 0;
        }
        // Inactive positions are irrelevant. A second empty submission must not
        // replace the already-cleared uniforms, while reactivation must do so.
        retired[0].position.x = 999;
        valid &= fixture.update_particles(second, retired) == Result::ok;
        if (native) {
            const godot::PackedVector4Array unchanged =
                server->material_get_param(b.process_material->get_rid(), "slot_position");
            valid &= unchanged.size() == 15 && unchanged[0].x == 0;
        }
        valid &= fixture.update_particles(second, blue) == Result::ok;
        valid &= b.has_active_particles;
        if (native) {
            const godot::PackedVector4Array reactivated =
                server->material_get_param(b.process_material->get_rid(), "slot_position");
            valid &= reactivated.size() == 15 && reactivated[0].x == 2;
        }
        // Custom geometry may alternate with ordinary particles in the same pool.
        blue[0].custom_triangle = true;
        blue[0].triangle = {{{-2, -3, 0}, {4, 5, 0}, {6, 7, 0}}};
        valid &= fixture.update_particles(second, blue) == Result::ok;
        if (native) {
            const godot::PackedVector4Array triangle =
                server->material_get_param(b.draw_material->get_rid(), "slot_triangle_ab");
            valid &= triangle.size() == 15 && triangle[0].x == -2 && triangle[0].w == 5;
        }
        blue[0].custom_triangle = false;
        for (int i = 0; i < 4; ++i) {
            blue[0].position.x = 10 + i;
            valid &= fixture.update_particles(second, blue) == Result::ok;
            if (native) {
                const godot::PackedVector4Array positions =
                    server->material_get_param(b.process_material->get_rid(), "slot_position");
                const godot::PackedVector4Array data =
                    server->material_get_param(b.process_material->get_rid(), "slot_data");
                valid &= positions.size() == 15 && positions[0].x == 10 + i && data[0].w == 0;
            }
        }
        fixture.destroy_particles(first);
        valid &= fixture.update_particles(second, blue) == Result::ok;
        fixture.destroy_particles(second);

    } catch (...) {
        valid = false;
    }
    memdelete(viewport);
    return valid;
}
godot::Dictionary ServerRenderer::presentation_snapshot() {
    publish_entity_frame();
    const auto history = [](const PoseHistory& pose) {
        godot::Dictionary result;
        result["previous"] = pose.previous;
        result["current"] = pose.current;
        result["presented"] = pose.presented;
        return result;
    };
    godot::Dictionary result, instances;
    godot::Array quads;
    for (const auto& points : aspect_hud_pixels_) {
        godot::Array quad;
        for (const auto& p : points) quad.push_back(p);
        quads.push_back(quad);
    }
    result["aspect_hud_pixels"] = quads;
    result["camera_hidden_instances"] = static_cast<int>(bridge_.camera_hidden_count());
    result["camera_near"] = first_person_ ? .1f : scene_settings_.near_distance;
    result["chrome_materials"] = static_cast<int>(chrome_materials_.size());
    result["chrome_mapping_enabled"] = chrome_options_.enabled.value_or(false);
    for (const auto& [id, pose] : instance_poses_)
        instances[static_cast<int64_t>(id)] = history(pose);
    result["instances"] = instances;
    result["camera"] = history(camera_pose_);
    result["previous_fov"] = previous_camera_fov_;
    result["current_fov"] = camera_fov_;
    result["presented_fov"] = presented_camera_fov_;
    return result;
}
void ServerRenderer::begin_simulation_tick() {
    publish_entity_frame();
    for (auto& [id, pose] : instance_poses_)
        pose.previous = pose.current;
    camera_pose_.previous = camera_pose_.current;
    previous_camera_fov_ = camera_fov_;
}
void ServerRenderer::set_paused(bool paused) {
    particles_paused_ = paused;
    for (const auto& [id, system] : particle_systems_)
        system.node->set_speed_scale(paused ? 0 : 1);
}
void ServerRenderer::reset_interpolation() { begin_simulation_tick(); }
void ServerRenderer::reset_camera_interpolation() {
    publish_entity_frame();
    camera_pose_.previous = camera_pose_.current;
    previous_camera_fov_ = camera_fov_;
}
void ServerRenderer::set_interpolation_enabled(bool enabled) {
    if (interpolation_enabled_ == enabled)
        return;
    reset_interpolation();
    if (!enabled)
        present_interpolated(1);
    interpolation_enabled_ = enabled;
}
Vec3 ServerRenderer::interpolated_camera_position(double alpha) {
    publish_entity_frame();
    const auto pose =
        camera_pose_.previous.interpolate_with(camera_pose_.current, std::clamp(alpha, 0.0, 1.0));
    Vec3 position{pose.origin.x, pose.origin.y, pose.origin.z};
    return original_coordinates_ ? original_to_godot(position) : position;
}
void ServerRenderer::present_interpolated(double alpha) {
    publish_entity_frame();
    const auto weight = static_cast<float>(std::clamp(alpha, 0.0, 1.0));
    for (auto& [id, pose] : instance_poses_) {
        // Also submit settled histories: their last displayed pose may still be
        // between the preceding snapshots when an owner stops updating.
        if (pose.previous == pose.current && pose.presented == pose.current) {
            count_presentation(PresentationMetric::transform_skips);
            continue;
        }
        bridge_.interpolate(pose, *instances_.at(id), weight);
        count_presentation(PresentationMetric::transform_submissions);
    }
    const auto camera = camera_pose_.previous.interpolate_with(camera_pose_.current, weight);
    camera_pose_.presented = camera;
    camera_->set_transform(camera);
    update_ground_contacts(camera.origin);
    presented_camera_fov_ = previous_camera_fov_ + (camera_fov_ - previous_camera_fov_) * weight;
    camera_->set_perspective(presented_camera_fov_, first_person_ ? .1f : scene_settings_.near_distance,
                                    scene_settings_.far_distance);
}
RaceDebugCamera ServerRenderer::race_debug_camera(double alpha) {
    publish_entity_frame();
    const auto pose =
        camera_pose_.previous.interpolate_with(camera_pose_.current, std::clamp(alpha, 0.0, 1.0));
    const auto vector = [&](godot::Vector3 v) {
        Vec3 value{v.x, v.y, v.z};
        return original_coordinates_ ? original_to_godot(value) : value;
    };
    return {vector(pose.origin),
            vector(pose.basis.get_column(0)),
            vector(pose.basis.get_column(1)),
            vector(-pose.basis.get_column(2)),
            previous_camera_fov_ + (camera_fov_ - previous_camera_fov_) *
                                       static_cast<float>(std::clamp(alpha, 0.0, 1.0)),
            first_person_ ? .1f : scene_settings_.near_distance};
}
std::size_t ServerRenderer::live_rids() const {
    return meshes_.size() + instances_.size() + textures_.size() + world_textures_.size() +
           materials_.size() * 2 + instance_color_materials_.size() + 3 + (environment_.is_valid() ? 1 : 0) +
           (light_ ? 2 : 0) +
           (sky_.is_valid() ? 1 : 0) + (sky_material_.is_valid() ? 2 : 0) + particle_systems_.size() * 5 +
           particle_process_shaders_.size() + particle_draw_shaders_.size() +
           ((hud_canvas_ != nullptr) ? 2 : 0);
}
TextureHandle ServerRenderer::upload_texture(std::uint32_t width, std::uint32_t height,
                                             std::span<const std::byte> rgba) {
    if (!width || !height || rgba.size() != static_cast<std::size_t>(width) * height * 4)
        return {};
    godot::PackedByteArray pixels;
    pixels.resize(static_cast<std::int64_t>(rgba.size()));
    std::memcpy(pixels.ptrw(), rgba.data(), rgba.size());
    const auto image =
        godot::Image::create_from_data(width, height, false, godot::Image::FORMAT_RGBA8, pixels);
    trace_resource(FrameResource::texture);
    const auto resource = godot::ImageTexture::create_from_image(image);
    const auto id = next_handle_++;
    textures_.emplace(id, resource);
    texture_sources_.emplace(id, image);
    return {id};
}
std::string ServerRenderer::surface_shader(const MaterialSettings& settings, bool enhanced) const {
    std::string code;
    const auto define = [&](bool enabled, const char* name) {
        if (enabled)
            code += std::string("#define ") + name + "\n";
    };
    const auto path = godot::String::utf8(settings.texture_name.c_str()).to_lower();
    const auto name = path.get_file();
    const bool world = settings.texture_name.starts_with("Tracks/") &&
                       settings.texture_name.find("/World/") != std::string::npos;
    const bool glass = name.contains("glass") || name.contains("windshield");
    const bool body_atlas = vehicle_finish_tile(path) >= 0;
    const bool wheel = path.begins_with("cars/") && path.contains("/tires/");
    const bool wheel_atlas = wheel && (name == "xwheels01.bmp" || name == "wheelsgar.bmp");
    const bool lens = path.begins_with("cars/") && (name == "brak.bmp" || name == "xxbrak.bmp");
    const bool paint = body_atlas || (!wheel && !glass && !lens && (settings.vehicle_paint || settings.chrome_map.value));
    const bool lit = enhanced && settings.depth_test && settings.alpha_mode != AlphaMode::additive &&
                     (!settings.billboard_y || world) &&
                     (settings.alpha_mode != AlphaMode::blend || world || paint || glass);
    define(lit && settings.garage_material, "RW_GARAGE");
    define(lit && settings.garage_material && (paint || glass || wheel_atlas || lens), "RW_ROOM_REFLECTION");
    define(lit && !settings.garage_material, "RW_TRACK_LIGHT");
    const auto surface = ground_materials_.find(name.utf8().get_data());
    auto kind = surface != ground_materials_.end() ? surface->second : GroundKind::none;
    // Preserve the basic material treatment for add-on tracks without an art profile.
    if (ground_materials_.empty() && lit && world) {
        if (name == "icrdbrdg.bmp") kind = GroundKind::ice;
        else if (name.begins_with("grass") || name == "snow.bmp") kind = GroundKind::verge;
        else if (name.contains("sidewalk") || name == "tunsdwlkint.bmp") kind = GroundKind::curb;
        else if (name.contains("gravel") || name == "gravl.bmp" || name == "cobblestone.bmp" ||
                 name == "sand.bmp" || name == "dsand.bmp" || name == "ground.bmp" ||
                 name.begins_with("mineflor") || name.begins_with("valflor") || name == "cavflr.bmp")
            kind = GroundKind::grit;
        else if (name.contains("road") || name.begins_with("tunrd") || name.begins_with("tunfl") ||
                 name.begins_with("statflr") || name.begins_with("mettunflr") || name == "rddrk.bmp" ||
                 name == "tnrdshd.bmp" || name == "citrd.bmp" || name == "citstrt.bmp" ||
                 name == "citalley.bmp" || name == "cinter.bmp" || name == "cstart.bmp" ||
                 name == "splitrd.bmp" || name == "turn1.bmp" || name == "turn2.bmp" ||
                 name == "turnb.bmp" || name == "turnt.bmp" || name == "start.bmp")
            kind = GroundKind::pavement;
    }
    const bool ground = lit && world && !settings.billboard_y && kind != GroundKind::none;
    define(ground, "RW_ROAD");
    define(ground && !ground_materials_.empty() && kind != GroundKind::verge && kind != GroundKind::curb, "RW_COURSE");
    define(kind == GroundKind::verge, "RW_SOFT_GROUND");
    define(kind == GroundKind::sand, "RW_SAND");
    define(kind == GroundKind::snow, "RW_SNOW");
    define(kind == GroundKind::metal, "RW_METAL_FLOOR");
    define(kind == GroundKind::stone, "RW_STONE");
    define(kind == GroundKind::curb, "RW_CURB");
    define(kind == GroundKind::ice, "RW_ICE");
    define(kind == GroundKind::grit || kind == GroundKind::sand, "RW_AGGREGATE");
    define(ground && enhanced_track_ == "dark forest" && name == "rddrk.bmp", "RW_TUNNEL_LANE");
    define(lit && body_atlas, "RW_BODY_ATLAS");
    define(lit && wheel, "RW_TIRE");
    define(lit && wheel_atlas, "RW_WHEEL_ATLAS");
    define(lit && lens, "RW_LENS");
    define(lit && (paint || wheel || lens || glass), "RW_VEHICLE_FINISH");
    define(lit && glass, "RW_GLASS");
    define(lit && world && settings.billboard_y, "RW_LEAF");
    define(lit, "RW_ENHANCED");
    define(enhanced && settings.alpha_mode == AlphaMode::cutout,
           "RW_ALPHA_SCISSOR");
    define(lit && paint, "RW_PAINT");
    define(settings.unshaded && !lit, "RW_UNSHADED");
    define(!lit && settings.chrome_map.value != 0, "RW_CHROME");
    define(settings.depth_write && settings.depth_test, "RW_DEPTH_WRITE");
    define(!settings.depth_test, "RW_NO_DEPTH_TEST");
    define(settings.fog && !enhanced, "RW_FOG");
    define(settings.alpha_mode == AlphaMode::additive, "RW_ADDITIVE");
    define(settings.opaque_alpha_only, "RW_OPAQUE_ALPHA_ONLY");
    define(settings.billboard_y, "RW_BILLBOARD_Y");
    define(settings.alpha_mode == AlphaMode::blend || settings.alpha_mode == AlphaMode::additive ||
               (settings.alpha_mode == AlphaMode::cutout && !settings.opaque_alpha_only),
           "RW_ALPHA");
    return shaders::shader_variant(shaders::original_surface, code);
}
MaterialHandle ServerRenderer::create_material(TextureHandle texture, std::array<float, 4> color,
                                               bool transparent) {
    MaterialSettings settings;
    settings.color = color;
    settings.unshaded = true;
    settings.alpha_mode = transparent ? AlphaMode::cutout : AlphaMode::opaque;
    return create_material(texture, settings);
}
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004dce9b
MaterialHandle ServerRenderer::create_material(TextureHandle texture,
                                               const MaterialSettings& settings) {
    const auto found = textures_.find(texture.value);
    if (found == textures_.end())
        return {};
    const auto chrome = textures_.find(settings.chrome_map.value);
    if (settings.chrome_map.value && chrome == textures_.end())
        return {};
    trace_resource(FrameResource::material);
    const bool enhanced = classic_active() || (settings.garage_material && graphics_settings_.pipeline == GraphicsPipeline::enhanced);
    const auto source_code = surface_shader(settings, enhanced);
    godot::Ref<godot::ShaderMaterial> surface;
    surface.instantiate();
    surface->set_shader(compiled_surface_shader(source_code));
    if (enhanced)
        bind_vehicle_finish(surface, settings);
    if (classic_active()) configure_cloud_shadow(surface);
    bind_interior(surface);
    const auto world = world_texture(texture);
    surface->set_shader_parameter("diffuse_map", world);
    if (settings.chrome_map.value) {
        surface->set_shader_parameter("chrome_map", chrome->second);
        surface->set_shader_parameter("chrome_base_map", world);
        surface->set_shader_parameter("chrome_material_color",
            godot::Color(settings.color[0], settings.color[1], settings.color[2], settings.color[3]));
        const auto direction = original_coordinates_
            ? original_to_godot(scene_settings_.directional_light) : scene_settings_.directional_light;
        surface->set_shader_parameter("chrome_light_direction",
                                    godot::Vector3(direction.x, direction.y, direction.z));
        surface->set_shader_parameter("chrome_ambient", scene_settings_.ambient_light);
        surface->set_shader_parameter("chrome_fog_color",
            godot::Vector3(scene_settings_.fog_color.x, scene_settings_.fog_color.y,
                           scene_settings_.fog_color.z));
    }
    surface->set_shader_parameter(
        "tint",
        godot::Color(settings.color[0], settings.color[1], settings.color[2], settings.color[3]));
    if (settings.fog) {
        surface->set_shader_parameter("original_fog_color",
                                    godot::Color(scene_settings_.fog_color.x,
                                                 scene_settings_.fog_color.y,
                                                 scene_settings_.fog_color.z));
        surface->set_shader_parameter("original_fog_start", scene_settings_.far_distance * .7f);
        surface->set_shader_parameter("original_fog_end", scene_settings_.far_distance);
    }
    const auto id = next_handle_++;
    materials_.emplace(id, surface);
    surface_settings_[id] = settings;
    if (settings.chrome_map.value)
        chrome_materials_.insert(id);
    if (settings.billboard_y)
        billboard_materials_.insert(id);
    material_diffuse_[id] = texture.value;
    material_textures_.emplace(id, world);
    material_shader_sources_.emplace(id, source_code);
    return {id};
}
void ServerRenderer::create_fog_fixture(float aspect) {
    SceneSettings scene;
    scene.far_distance = 200;
    configure_scene(scene);
    const std::array<std::byte, 4> white{std::byte{255}, std::byte{255}, std::byte{255},
                                         std::byte{255}};
    const auto texture = upload_texture(1, 1, white);
    for (int row = 0; row < 2; ++row)
        for (int i = 0; i < 4; ++i) {
            const float depth = std::array<float, 4>{100, 155, 185, 199}[i];
            const float half_height = depth * std::tan(25.0f * .0174532925199433f);
            const float x = (i * .4f - .6f) * half_height * aspect;
            const float y = (row == 0 ? .4f : -.4f) * half_height;
            const float dx = .12f * half_height * aspect, dy = .2f * half_height;
            const std::array<Vec3, 4> vertices{{{x - dx, y - dy, -depth},
                                                {x + dx, y - dy, -depth},
                                                {x + dx, y + dy, -depth},
                                                {x - dx, y + dy, -depth}}};
            const std::array<std::array<float, 2>, 4> uv{};
            // Godot uses clockwise front faces; fixture coordinates are right handed.
            const std::array<std::uint32_t, 6> indices{0, 2, 1, 0, 3, 2};
            MaterialSettings material;
            material.unshaded = true;
            material.fog = row == 0;
            const auto mesh =
                upload_surface(vertices, uv, indices, create_material(texture, material));
            create_instance(mesh);
        }
    update_camera({}, 50);
}
void ServerRenderer::create_billboard_fixture() {
    SceneSettings settings;
    settings.far_distance = 100;
    configure_scene(settings);
    const std::array<std::byte, 8> colors{std::byte{255}, std::byte{0},  std::byte{0},
                                          std::byte{255}, std::byte{0},  std::byte{0},
                                          std::byte{255}, std::byte{255}};
    const auto texture = upload_texture(2, 1, colors);
    MaterialSettings material;
    material.unshaded = true;
    material.fog = false;
    material.billboard_y = true;
    const auto handle = create_material(texture, material);
    // Same +Z winding and decreasing-X U direction as original tree sprites.
    const std::array<Vec3, 4> positions{
        {{1.5f, -1, .35f}, {-1.5f, -1, .35f}, {-1.5f, 1, .35f}, {1.5f, 1, .35f}}};
    const std::array<std::array<float, 2>, 4> uv{
        {{.25f, .5f}, {.75f, .5f}, {.75f, .5f}, {.25f, .5f}}};
    const std::array<std::uint32_t, 6> indices{2, 1, 0, 0, 3, 2};
    const auto mesh = upload_surface(positions, uv, indices, handle);
    const auto instance = create_instance(mesh);
    set_instance_static(instance, true);
    update_instance(instance, {});
}
godot::Dictionary ServerRenderer::create_chrome_fixture(float aspect) {
    SceneSettings scene;
    scene.near_distance = .1f;
    scene.far_distance = 5;
    scene.ambient_light = .25f;
    scene.directional_light = {0, 0, 1};
    scene.fog_color = {16.f / 255, 48.f / 255, 80.f / 255};
    configure_scene(scene);
    const std::array<std::byte, 4> base_pixels{
        std::byte{64}, std::byte{32}, std::byte{16}, std::byte{255}};
    const std::array<std::byte, 16> chrome_pixels{
        std::byte{64}, std::byte{0}, std::byte{0}, std::byte{0},
        std::byte{0}, std::byte{96}, std::byte{0}, std::byte{0},
        std::byte{0}, std::byte{0}, std::byte{128}, std::byte{0},
        std::byte{32}, std::byte{48}, std::byte{64}, std::byte{0}};
    const auto base = upload_texture(1, 1, base_pixels);
    const auto chrome = upload_texture(2, 2, chrome_pixels);
    const std::array<std::byte, 4> bright_pixels{
        std::byte{224}, std::byte{208}, std::byte{192}, std::byte{255}};
    const auto bright = upload_texture(1, 1, bright_pixels);
    const float half_y = 4.f * std::tan(25.f * .0174532925199433f);
    const float half_x = half_y * aspect;
    godot::Array samples;
    const std::array<Vec3, 4> corners{
        {{-.5f, .5f, 1}, {.5f, .5f, 1}, {-.5f, -.5f, 1}, {.5f, -.5f, 1}}};
    const std::array<Vec3, 4> reflection{
        {{64, 0, 0}, {0, 96, 0}, {0, 0, 128}, {32, 48, 64}}};
    for (int i = 0; i < 12; ++i) {
        const float x = (i % 4 + .5f) / 4, y = (i / 4 + .5f) / 3;
        const float dx = half_x * .17f, dy = half_y * .23f;
        const std::array<Vec3, 4> positions{
            {{-dx, -dy, 0}, {dx, -dy, 0}, {dx, dy, 0}, {-dx, dy, 0}}};
        std::array<Vec3, 4> normals;
        normals.fill(corners[i < 4 ? i : 0]);
        Vec3 added = reflection[i < 4 ? i : 0];
        if (i == 4) { normals.fill({2.5f, .5f, 1}); added = reflection[1]; }
        if (i == 5) { normals.fill({-.5f, -2.5f, 1}); added = reflection[2]; }
        if (i == 6) {
            normals = {{{-.5f, -.5f, 1}, {.5f, -.5f, 1},
                         {.5f, .5f, 1}, {-.5f, .5f, 1}}};
            added = {24, 36, 48};
        }
        if (i == 7) added = reflection[2];
        if (i == 8) { normals.fill({0, 0, 1}); added = {24, 36, 48}; }
        MaterialSettings settings;
        settings.unshaded = i != 8;
        settings.fog = i == 9;
        settings.chrome_map = i == 10 ? TextureHandle{} : chrome;
        const std::array<std::array<float, 2>, 4> uv{};
        const std::array<std::uint32_t, 6> indices{0, 2, 1, 0, 3, 2};
        std::array<std::array<float, 4>, 4> colors;
        colors.fill({1, 1, 1, 1});
        const auto material = create_material(i == 11 ? bright : base, settings);
        const auto mesh = upload_surface(positions, uv, indices, material, normals, colors);
        const auto instance = create_instance(mesh);
        Transform pose;
        pose.origin = {(2 * x - 1) * half_x, (1 - 2 * y) * half_y, -4};
        if (i == 7) pose.basis = {{{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}}};
        update_instance(instance, pose);
        Vec3 expected{64 + added.x, 32 + added.y, 16 + added.z};
        if (i == 8) expected = {16 + added.x, 8 + added.y, 4 + added.z};
        if (i == 9) expected = {(expected.x * 2 + 16) / 3,
                                (expected.y * 2 + 48) / 3, (expected.z * 2 + 80) / 3};
        if (i == 10) expected = {64, 32, 16};
        if (i == 11) expected = {255, 208, 192};
        godot::Dictionary sample;
        sample["position"] = godot::Vector2(x, y);
        sample["color"] = godot::Color(expected.x / 255, expected.y / 255, expected.z / 255);
        sample["label"] = godot::String::num_int64(i);
        samples.push_back(sample);
    }
    update_camera({}, 50);
    godot::Dictionary result;
    result["samples"] = samples;
    return result;
}
// RE-STUB: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004dbeb5
// Original modern-profile vertex fog only; legacy capability fallback remains outside this adapter.
void ServerRenderer::configure_scene(const SceneSettings& settings) {
    scene_settings_ = settings;
    if (!environment_.is_valid()) {
        environment_.instantiate();
        bridge_.create_node<godot::WorldEnvironment>("Environment")->set_environment(environment_);
        light_ = bridge_.create_node<godot::DirectionalLight3D>("Sun");
    }
    const godot::Color fog(settings.fog_color.x, settings.fog_color.y, settings.fog_color.z);
    environment_->set_background(sky_.is_valid() ? godot::Environment::BG_SKY : godot::Environment::BG_COLOR);
    environment_->set_bg_color(fog);
    if (classic_active()) {
        configure_enhanced_lighting(settings.far_distance, configure_atmosphere_);
        configure_atmosphere_ = false;
        if (sky_material_.is_valid()) {
            const auto scale = original_sky_transform({}, settings.far_distance);
            sky_material_->set_shader_parameter("original_scale",
                godot::Vector3(scale.basis[0].x, scale.basis[1].y, scale.basis[2].z));
            sky_material_->set_shader_parameter("camera_height", settings.camera_height);
        }
        return;
    }
    environment_->set_ambient_source(godot::Environment::AMBIENT_SOURCE_COLOR);
    environment_->set_ambient_light_color({settings.ambient_light, settings.ambient_light, settings.ambient_light});
    environment_->set_fog_enabled(true);
    environment_->set_fog_mode(godot::Environment::FOG_MODE_DEPTH);
    environment_->set_fog_light_color(fog);
    environment_->set_fog_sky_affect(0);
    environment_->set_fog_depth_begin(settings.far_distance * .7f);
    environment_->set_fog_depth_end(settings.far_distance);
    // Native depth fog is radial smoothstep; the original vertex-linear path is
    // supplied through Godot's FOG output instead. Keep sky/particle overrides.
    const auto update_material = [&](std::uint64_t id, godot::RID material) {
        server_->material_set_param(material, "original_fog_color", fog);
        server_->material_set_param(material, "original_fog_start", settings.far_distance * .7f);
        server_->material_set_param(material, "original_fog_end", settings.far_distance);
        if (chrome_materials_.contains(id)) {
            const auto direction = original_coordinates_
                ? original_to_godot(settings.directional_light) : settings.directional_light;
            server_->material_set_param(material, "chrome_light_direction",
                                       godot::Vector3(direction.x, direction.y, direction.z));
            server_->material_set_param(material, "chrome_ambient", settings.ambient_light);
            server_->material_set_param(material, "chrome_fog_color",
                godot::Vector3(settings.fog_color.x, settings.fog_color.y, settings.fog_color.z));
        }
    };
    for (const auto& [id, material] : materials_)
        update_material(id, material->get_rid());
    for (const auto& [id, color] : instance_color_materials_)
        update_material(color.source, color.material->get_rid());
    auto direction = original_coordinates_ ? original_to_godot(settings.directional_light)
                                           : settings.directional_light;
    godot::Transform3D light_transform;
    const godot::Vector3 backward(-direction.x, -direction.y, -direction.z);
    const auto right = godot::Vector3(0, 1, 0).cross(backward).normalized();
    light_transform.basis.set_column(0, right);
    light_transform.basis.set_column(1, backward.cross(right).normalized());
    light_transform.basis.set_column(2, backward.normalized());
    light_->set_transform(light_transform);
    light_->set_color(godot::Color(1, 1, 1));
    light_->set_param(godot::Light3D::PARAM_ENERGY, 1.0f);
    if (sky_material_.is_valid()) {
        const auto scale = original_sky_transform({}, settings.far_distance);
        server_->material_set_param(
            sky_material_->get_rid(), "original_scale",
            godot::Vector3(scale.basis[0].x, scale.basis[1].y, scale.basis[2].z));
        server_->material_set_param(sky_material_->get_rid(), "camera_height", settings.camera_height);
    }
}
MeshHandle ServerRenderer::upload_surface(std::span<const Vec3> positions,
                                          std::span<const std::array<float, 2>> uv,
                                          std::span<const std::uint32_t> indices,
                                          MaterialHandle material) {
    return upload_surface(positions, uv, indices, material, {}, {});
}
MeshHandle ServerRenderer::upload_surface(std::span<const Vec3> positions,
                                          std::span<const std::array<float, 2>> uv,
                                          std::span<const std::uint32_t> indices,
                                          MaterialHandle material, std::span<const Vec3> normals,
                                          std::span<const std::array<float, 4>> colors) {
    return write_dynamic_surface({}, positions, uv, indices, material, normals, colors);
}
MeshHandle ServerRenderer::reserve_dynamic_mesh() {
    godot::Ref<godot::ArrayMesh> mesh;
    mesh.instantiate();
    const auto id = next_handle_++;
    meshes_.emplace(id, mesh);
    trace_resource(FrameResource::mesh);
    return {id};
}
MeshHandle ServerRenderer::write_dynamic_surface(MeshHandle existing,
    std::span<const Vec3> positions, std::span<const std::array<float, 2>> uv,
    std::span<const std::uint32_t> indices, MaterialHandle material,
    std::span<const Vec3> normals, std::span<const std::array<float, 4>> colors) {
    if (existing.value && !meshes_.contains(existing.value))
        return {};
    if ((!normals.empty() && normals.size() != positions.size()) ||
        (!colors.empty() && colors.size() != positions.size()))
        return {};
    const auto found = materials_.find(material.value);
    if (found == materials_.end() || positions.size() != uv.size() || positions.empty() ||
        indices.empty() || indices.size() % 3)
        return {};
    for (auto index : indices)
        if (index >= positions.size())
            return {};
    godot::PackedVector3Array vertices;
    godot::PackedVector2Array coordinates;
    godot::PackedVector3Array vertex_normals;
    godot::PackedColorArray vertex_colors;
    godot::PackedInt32Array triangles;
    godot::PackedFloat32Array chrome_normals;
    const bool chrome = chrome_materials_.contains(material.value);
    if (chrome && normals.size() != positions.size())
        return {};
    if (chrome)
        chrome_normals.resize(static_cast<std::int64_t>(normals.size() * 3));
    for (std::size_t i = 0; i < positions.size(); ++i) {
        const auto p = original_coordinates_ ? original_to_godot(positions[i]) : positions[i];
        vertices.push_back({p.x, p.y, p.z});
        if (i < normals.size()) {
            const auto n = original_coordinates_ ? original_to_godot(normals[i]) : normals[i];
            vertex_normals.push_back({n.x, n.y, n.z});
            if (chrome) {
                chrome_normals.set(i * 3, n.x);
                chrome_normals.set(i * 3 + 1, n.y);
                chrome_normals.set(i * 3 + 2, n.z);
            }
        }
        if (i < colors.size()) {
            const auto c = colors[i];
            vertex_colors.push_back({c[0], c[1], c[2], c[3]});
        }
        coordinates.push_back({uv[i][0], uv[i][1]});
    }
    for (auto index : indices)
        triangles.push_back(static_cast<std::int32_t>(index));
    godot::Array arrays;
    arrays.resize(godot::RenderingServer::ARRAY_MAX);
    arrays[godot::RenderingServer::ARRAY_VERTEX] = vertices;
    arrays[godot::RenderingServer::ARRAY_TEX_UV] = coordinates;
    if (vertex_normals.is_empty() && (!enhanced_track_.empty() ||
        (surface_settings_.contains(material.value) && surface_settings_.at(material.value).garage_material &&
         graphics_settings_.pipeline == GraphicsPipeline::enhanced))) {
        vertex_normals.resize(vertices.size());
        for (size_t i = 0; i < indices.size(); i += 3) {
            const auto a = indices[i], b = indices[i + 1], c = indices[i + 2];
            const auto normal = (vertices[c] - vertices[a]).cross(vertices[b] - vertices[a]);
            for (auto index : {a, b, c})
                vertex_normals.set(index, vertex_normals[index] + normal);
        }
        for (int64_t i = 0; i < vertex_normals.size(); ++i)
            vertex_normals.set(i, vertex_normals[i].normalized());
    }
    if (!vertex_normals.is_empty())
        arrays[godot::RenderingServer::ARRAY_NORMAL] = vertex_normals;
    if (!vertex_colors.is_empty())
        arrays[godot::RenderingServer::ARRAY_COLOR] = vertex_colors;
    arrays[godot::RenderingServer::ARRAY_INDEX] = triangles;
    std::uint64_t format{};
    if (chrome) {
        arrays[godot::RenderingServer::ARRAY_CUSTOM0] = chrome_normals;
        format = static_cast<std::uint64_t>(godot::RenderingServer::ARRAY_CUSTOM_RGB_FLOAT)
                 << godot::RenderingServer::ARRAY_FORMAT_CUSTOM0_SHIFT;
    }
    godot::Ref<godot::ArrayMesh> geometry;
    if (existing.value) {
        geometry = meshes_.at(existing.value);
        geometry->clear_surfaces();
    } else {
        trace_resource(FrameResource::mesh);
        geometry.instantiate();
    }
    geometry->add_surface_from_arrays(godot::Mesh::PRIMITIVE_TRIANGLES, arrays,
                                          {}, {}, format);
    geometry->surface_set_material(0, found->second);
    if (billboard_materials_.contains(material.value)) {
        float radius = 0, minimum_y = positions.front().y, maximum_y = minimum_y;
        for (const auto p : positions) {
            radius = std::max(radius, std::sqrt(p.x * p.x + p.z * p.z));
            minimum_y = std::min(minimum_y, p.y);
            maximum_y = std::max(maximum_y, p.y);
        }
        // The GPU rotates the mesh outside its serialized flat-plane bounds.
        geometry->set_custom_aabb(
            godot::AABB({-radius, minimum_y, -radius},
                             {radius * 2, std::max(maximum_y - minimum_y, .001f), radius * 2}));
    }
    if (!existing.value) {
        existing = {next_handle_++};
        meshes_.emplace(existing.value, geometry);
    }
    const auto& settings=surface_settings_.at(material.value);
    if (settings.garage_material || settings.texture_name.starts_with("Tracks/")) {
        uint64_t key=interior_hash(1469598103934665603ULL,positions.data(),positions.size_bytes());
        key=interior_hash(key,uv.data(),uv.size_bytes());
        interior_mesh_keys_[existing.value]=interior_hash(key,indices.data(),indices.size_bytes());
    }
    mesh_materials_[existing.value] = material.value;
    return existing;
}
void ServerRenderer::clear_sky() {
    if (environment_.is_valid()) {
        environment_->set_sky({});
        environment_->set_background(godot::Environment::BG_COLOR);
    }
    sky_.unref();
    sky_material_.unref();
    still_sky_shader_.unref();
    cloud_sky_shader_.unref();
}
Result ServerRenderer::configure_sky(std::span<const Vec3> positions,
                                     std::span<const std::array<float, 2>> uv,
                                     std::span<const std::uint32_t> indices,
                                     MaterialHandle material) {
    const auto texture = material_textures_.find(material.value);
    if (!environment_.is_valid() || texture == material_textures_.end() ||
        positions.size() != uv.size() || indices.empty() || indices.size() % 3)
        return Result::invalid_argument;
    clear_sky();
    sky_triangles_.clear();
    const auto scale = original_sky_transform({}, scene_settings_.far_distance);
    std::ostringstream code;
    code << std::setprecision(std::numeric_limits<float>::max_digits10);
    code << "shader_type sky; uniform sampler2D "
            "original_texture:source_color,filter_linear,repeat_enable; uniform vec3 "
            "original_scale; uniform float camera_height; uniform bool hemisphere; uniform vec3 sky_tint : source_color; "
            "uniform vec3 haze_tint : source_color; uniform float scatter; uniform float disk_energy; uniform float solar_radius; uniform float solar_halo; uniform bool ridge_enabled; uniform bool ridge_debug; uniform sampler2D ridge_map: filter_linear, repeat_enable;";
    code << shaders::clouds;
    code << "vec3 hit_triangle(vec3 d,vec3 a,vec3 b,vec3 c){vec3 "
            "sc=original_scale;a=a*sc-vec3(0,camera_height,0);b=b*sc-vec3(0,camera_height,0);c=c*"
            "sc-vec3(0,camera_height,0);vec3 e=b-a;vec3 f=c-a;vec3 p=cross(d,f);float "
            "k=dot(e,p);if(abs(k)<.000001)return vec3(-1);vec3 t=-a;float u=dot(t,p)/k;vec3 "
            "q=cross(t,e);float v=dot(d,q)/k;float "
            "distance=dot(f,q)/k;if(u<0.0||v<0.0||u+v>1.0||distance<=0.0)return vec3(-1);return "
            "vec3(distance,u,v);}";
    const auto sky_preamble = code.str();
    code.str({});
    code << "vec3 d=vec3(EYEDIR.x,EYEDIR.y,-EYEDIR.z);float nearest=1e20;vec2 "
            "tc=vec2(0);vec3 h;";
    const auto vertex = [&](Vec3 p) { code << "vec3(" << p.x << "," << p.y << "," << p.z << ")"; };
    const auto coordinate = [&](std::array<float, 2> p) {
        code << "vec2(" << p[0] << "," << p[1] << ")";
    };
    for (std::size_t i = 0; i < indices.size(); i += 3) {
        const auto a = indices[i], b = indices[i + 1], c = indices[i + 2];
        if (a >= positions.size() || b >= positions.size() || c >= positions.size())
            return Result::invalid_argument;
        for (auto index : {a,b,c}) {
            const auto p=positions[index];
            sky_triangles_.push_back({{p.x*scale.basis[0].x,p.y*scale.basis[1].y-scene_settings_.camera_height,
                -p.z*scale.basis[2].z},{uv[index][0],uv[index][1]}});
        }
        code << "h=hit_triangle(d,";
        vertex(positions[a]);
        code << ",";
        vertex(positions[b]);
        code << ",";
        vertex(positions[c]);
        code << ");if(h.x>0.0&&h.x<nearest){nearest=h.x;tc=";
        coordinate(uv[a]);
        code << "*(1.0-h.y-h.z)+";
        coordinate(uv[b]);
        code << "*h.y+";
        coordinate(uv[c]);
        code << "*h.z;}";
    }
    code << "vec2 "
            "texel=1.0/"
            "vec2(textureSize(original_texture,0));COLOR=texture(original_texture,vec2(tc.x,clamp("
            "tc.y,.5*texel.y,1.0-.5*texel.y))).rgb;";
    code << "float ridge=ridge_enabled?texture(ridge_map,vec2(tc.x,0.5)).r:0.0;"
            "float aperture=ridge_enabled?smoothstep(ridge,ridge+.025,tc.y):1.0;";
    code << "if(AT_CUBEMAP_PASS && hemisphere){vec3 hemi=mix(haze_tint*0.32,sky_tint,"
            "smoothstep(-0.65,0.85,EYEDIR.y));COLOR=mix(hemi,COLOR,0.55*smoothstep(-0.2,0.4,EYEDIR.y));}"
            "float altitude=clamp(EYEDIR.y,0.0,1.0);"
            "float path_length=1.0/(0.18+altitude);"
            "float extinction=1.0-exp(-scatter*path_length);"
            "vec3 air=mix(haze_tint,sky_tint,smoothstep(0.0,0.65,altitude));"
            "float mu=LIGHT0_ENABLED?clamp(dot(EYEDIR,LIGHT0_DIRECTION),-1.0,1.0):0.0;"
            "COLOR=mix(COLOR,air*(0.75+0.25*mu*mu),extinction);"
            "if(LIGHT0_ENABLED && disk_energy>0.0){float angle=acos(mu);"
            "float mie=0.028/pow(max(0.08,1.49-1.4*mu),1.5);"
            "COLOR+=LIGHT0_COLOR*disk_energy*(aperture*(3.8*(1.0-smoothstep(.8*solar_radius,solar_radius,angle))+solar_halo*exp(-angle/(solar_radius*3.4))+scatter*mie));}";
    const auto panorama = code.str();
    still_sky_shader_.instantiate();
    still_sky_shader_->set_code(godot::String((sky_preamble+"void sky(){"+panorama+"if(ridge_debug) COLOR=vec3(aperture);}").c_str()));

    // Filter smooth density and silver lining at half resolution; preserve the native panorama and disk.
    auto cloud_header = sky_preamble;
    cloud_header.insert(cloud_header.find(';')+1, " render_mode use_half_res_pass;");
    const auto cloud_code = cloud_header + R"(
void sky() {
    if (AT_HALF_RES_PASS) {
        vec3 lighting = LIGHT0_ENABLED ? LIGHT0_DIRECTION : vec3(0.0,1.0,0.0);
        COLOR = vec3(cloud_volume(POSITION,EYEDIR,lighting,TIME),0.0);
        ALPHA = 1.0;
    } else {
)" + panorama + R"(
        vec3 shade = mix(haze_tint,sky_tint,.38)*.68;
        float sunlit = LIGHT0_ENABLED ? max(LIGHT0_DIRECTION.y,0.0) : 0.0;
        vec3 sunlight = LIGHT0_ENABLED && disk_energy>0.0 ? LIGHT0_COLOR : vec3(0.0);
        float lit=HALF_RES_COLOR.g;
        float rim=pow(max(mu,0.0),12.0)*lit*.60;
        vec3 cloud_colour=shade*(.75+.38*lit)+sunlight*(.10+lit*(.40+.36*sunlit)+rim);
        COLOR=mix(COLOR,cloud_colour,aperture*HALF_RES_COLOR.r);
        if(ridge_debug) COLOR=vec3(aperture);
    }
})";
    sky_.instantiate();
    cloud_sky_shader_.instantiate();
    cloud_sky_shader_->set_code(godot::String(cloud_code.c_str()));
    sky_material_.instantiate();
    sky_material_->set_shader(vfx_active() && classic_.clouds ? cloud_sky_shader_ : still_sky_shader_);
    sky_material_->set_shader_parameter("original_texture", texture->second);
    server_->material_set_param(
        sky_material_->get_rid(), "original_scale",
        godot::Vector3(scale.basis[0].x, scale.basis[1].y, scale.basis[2].z));
    server_->material_set_param(sky_material_->get_rid(), "camera_height", scene_settings_.camera_height);
    update_classic_sky();
    sky_->set_material(sky_material_);
    sky_->set_process_mode(godot::Sky::PROCESS_MODE_INCREMENTAL);
    environment_->set_sky(sky_);
    environment_->set_background(godot::Environment::BG_SKY);
    return Result::ok;
}
void ServerRenderer::prewarm_particles(std::uint32_t capacity, MaterialHandle material, bool tire,
                                       bool lower_atlas) {
    if (!capacity)
        return;
    const auto key = std::tuple{capacity, material.value, tire, lower_atlas};
    const auto handle = allocate_particles(capacity, material, tire, lower_atlas);
    if (!handle.value)
        throw std::runtime_error("Particle preparation failed");
    auto& system = particle_systems_.at(handle.value);
    system.node->set_visible(false);
    system.node->set_emitting(false);
    system.reserved = true;
    particle_warmups_[key].push_back(handle);
}
ParticleSystemHandle ServerRenderer::create_particles(std::uint32_t capacity,
                                                      MaterialHandle material, bool tire,
                                                      bool lower_atlas) {
    const auto found = particle_warmups_.find({capacity, material.value, tire, lower_atlas});
    if (found == particle_warmups_.end())
        return allocate_particles(capacity, material, tire, lower_atlas);
    const auto handle = found->second.back();
    found->second.pop_back();
    if (found->second.empty())
        particle_warmups_.erase(found);
    auto& system = particle_systems_.at(handle.value);
    system.reserved = false;
    system.node->set_visible(particles_visible_);
    system.node->set_emitting(true);
    return handle;
}
ParticleSystemHandle ServerRenderer::allocate_particles(std::uint32_t capacity,
                                                        MaterialHandle material, bool tire,
                                                        bool lower_atlas) {
    const auto texture = material_textures_.find(material.value);
    if (!capacity || capacity > 1024 || texture == material_textures_.end())
        return {};
    ParticleResources system;
    trace_resource(FrameResource::particles,
                   "particles:" + std::to_string(capacity) + (tire ? ":mix" : ":add"));
    system.capacity = capacity;
    system.node = bridge_.create_node<godot::GPUParticles3D>("Particles_" + godot::String::num_uint64(next_handle_));
    system.particles = system.node->get_base();
    system.geometry.instantiate();
    auto [process_entry, new_process] = particle_process_shaders_.try_emplace(capacity);
    if (new_process)
        process_entry->second.instantiate();
    system.process_material.instantiate();
    system.atlas = texture->second;
    system.lower_atlas = tire || lower_atlas;
    system.draw_material.instantiate();
    const auto count = std::to_string(capacity);
    const std::string process =
        "shader_type particles; render_mode disable_velocity; uniform vec4 slot_position[" + count +
        "]; uniform vec4 slot_color[" + count + "]; uniform vec4 slot_data[" + count +
        "]; uniform bool volume_draw;\n"
        "void start(){ VELOCITY=vec3(0.0); }\n"
        "void process(){\n"
        "    int i=int(INDEX); TRANSFORM=mat4(1.0); TRANSFORM[3].xyz=slot_position[i].xyz;\n"
        "    COLOR=slot_color[i]; CUSTOM=slot_data[i]; ACTIVE=true;\n"
        "    if (volume_draw && int(CUSTOM.w)==8) {\n"
        "        float yaw=slot_position[i].w; vec3 axis=vec3(sin(yaw),0,cos(yaw));\n"
        "        TRANSFORM[0].xyz=vec3(axis.z,0,-axis.x); TRANSFORM[2].xyz=axis;\n"
        "    }\n"
        "}";
    if (new_process)
        process_entry->second->set_code(godot::String(process.c_str()));
    system.process_material->set_shader(process_entry->second);
    auto draw_shader = [&](bool enhanced) {
        auto [entry, inserted] = particle_draw_shaders_.try_emplace(std::tuple{capacity, tire, enhanced});
        if (inserted) {
            auto draw = shaders::shader_variant(enhanced ? shaders::volume_particle : shaders::original_particle,
                std::string("#define RW_CUSTOM_GEOMETRY\n") + (tire ? "#define RW_TIRE\n" : "") +
                (enhanced ? "#define RW_VFX\n" : ""));
            draw.insert(draw.find("void vertex()"), "uniform vec4 slot_triangle_ab[" + count +
                        "]; uniform vec4 slot_triangle_c[" + count + "];\n");
            entry->second.instantiate();
            entry->second->set_code(godot::String(draw.c_str()));
        }
        return entry->second;
    };
    system.original_draw = draw_shader(false);
    if (!enhanced_track_.empty()) {
        system.enhanced_draw = draw_shader(true);
        if (particle_volume_box_.is_null()) {
            godot::PackedVector3Array corners;
            for (int i = 0; i < 8; ++i)
                corners.push_back({i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, i & 4 ? 1.f : -1.f});
            godot::PackedInt32Array faces;
            for (int i : {0,1,2,1,3,2, 4,6,5,5,6,7, 0,2,4,2,6,4, 1,5,3,3,5,7,
                          0,4,1,1,4,5, 2,3,6,3,7,6})
                faces.push_back(i);
            godot::Array box;
            box.resize(godot::Mesh::ARRAY_MAX);
            box[godot::Mesh::ARRAY_VERTEX] = corners;
            box[godot::Mesh::ARRAY_INDEX] = faces;
            particle_volume_box_.instantiate();
            particle_volume_box_->add_surface_from_arrays(godot::Mesh::PRIMITIVE_TRIANGLES, box);
        }
    }
    system.draw_material->set_shader(system.original_draw);
    system.draw_material->set_shader_parameter("original_texture", texture->second);
    if (tire || lower_atlas)
        server_->material_set_param(system.draw_material->get_rid(), "atlas_v", godot::Vector2(.609f, 1.0f));
    godot::PackedVector3Array vertices;
    vertices.push_back({-.25f, -.75f, 0});
    vertices.push_back({-.25f, .25f, 0});
    vertices.push_back({.75f, .25f, 0});
    godot::PackedVector2Array uv;
    uv.push_back({0, 0});
    uv.push_back({1, 0});
    uv.push_back({0, 1});
    godot::Array arrays;
    arrays.resize(godot::RenderingServer::ARRAY_MAX);
    arrays[godot::RenderingServer::ARRAY_VERTEX] = vertices;
    arrays[godot::RenderingServer::ARRAY_TEX_UV] = uv;
    system.geometry->add_surface_from_arrays(godot::Mesh::PRIMITIVE_TRIANGLES,
                                          arrays);
    system.geometry->surface_set_material(0, system.draw_material);
    system.node->set_visible(particles_visible_);
    system.node->set_speed_scale(particles_paused_ ? 0 : 1);
    system.node->set_amount(static_cast<int>(capacity));
    system.node->set_lifetime(86400.0);
    system.node->set_explosiveness_ratio(1.0f);
    system.node->set_use_local_coordinates(false);
    system.node->set_fixed_fps(0);
    system.node->set_cast_shadows_setting(godot::GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
    system.node->set_draw_order(godot::GPUParticles3D::DRAW_ORDER_VIEW_DEPTH);
    system.node->set_process_material(system.process_material);
    system.node->set_draw_passes(1);
    system.node->set_draw_pass_mesh(0, system.geometry);
    system.node->set_visibility_aabb(
        godot::AABB({-10000, -10000, -10000}, {20000, 20000, 20000}));
    system.node->set_emitting(true);
    const auto id = next_handle_++;
    particle_systems_.emplace(id, system);
    if (system.enhanced_draw.is_valid()) configure_particle_material(particle_systems_.at(id));
    std::vector<ParticleDrawState> empty(capacity);
    update_particles({id}, empty);
    return {id};
}
Result ServerRenderer::update_particles(ParticleSystemHandle handle,
                                        std::span<const ParticleDrawState> particles) {
    const auto found = particle_systems_.find(handle.value);
    if (found == particle_systems_.end() || particles.size() != found->second.capacity)
        return Result::invalid_argument;
    auto& system = found->second;
    const bool active = std::any_of(particles.begin(), particles.end(),
                                    [](const auto& particle) { return particle.active; });
    // Retired pools stay allocated for reuse. Clear them once, then avoid packing
    // and uploading five uniform arrays on every subsequent simulation tick.
    if (!active && !system.has_active_particles) {
        count_presentation(PresentationMetric::particle_empty_skips);
        return Result::ok;
    }
    system.has_active_particles = active;
    const bool custom = std::any_of(particles.begin(), particles.end(),
                                    [](const auto& p) { return p.active && p.custom_triangle; });
    count_presentation(PresentationMetric::particle_uploads);
    count_presentation(PresentationMetric::particle_upload_bytes,
                       particles.size() * (custom ? 80 : 48));
    count_presentation(PresentationMetric::particle_triangle_bytes,
                       custom ? particles.size() * 32 : 0);
    count_presentation(PresentationMetric::particle_array_submissions, custom ? 5 : 3);
    // Alternate buffers so the last material parameter reference can be released
    // before the buffer is written again. Count any remaining engine-side COW.
    auto& upload = system.uploads[system.next_upload];
    system.next_upload ^= 1;
    const auto writable = [&](godot::PackedVector4Array& array) {
        if (array.size() != static_cast<int64_t>(particles.size()))
            array.resize(static_cast<int64_t>(particles.size()));
        const auto* previous = array.ptr();
        auto* values = array.ptrw();
        if (values != previous)
            count_presentation(PresentationMetric::packed_buffer_detaches);
        return values;
    };
    auto* positions = writable(upload.positions);
    auto* colors = writable(upload.colors);
    auto* data = writable(upload.data);
    auto* triangles_ab = custom ? writable(upload.triangles_ab) : nullptr;
    auto* triangles_c = custom ? writable(upload.triangles_c) : nullptr;
    godot::AABB bounds;
    bool has_bounds = false;
    for (std::size_t i = 0; i < particles.size(); ++i) {
        const auto& p = particles[i];
        const auto position = original_coordinates_ ? original_to_godot(p.position) : p.position;
        float yaw = 0;
        if (p.medium == ParticleMedium::nitrous) {
            const auto d = original_coordinates_ ? original_to_godot(p.direction) : p.direction;
            yaw = std::atan2(d.x, d.z);
        }
        positions[i] = {position.x, position.y, position.z, yaw};
        if (p.active) {
            float radius = p.size;
            if (p.custom_triangle)
                for (const auto vertex : p.triangle)
                    radius = std::max(radius, std::max(std::abs(vertex.x), std::abs(vertex.y)));
            const godot::Vector3 center(position.x, position.y, position.z),
                extent(radius * 2.6f + 2.f, radius * 2.6f + 2.f, radius * 2.6f + 2.f);
            const godot::AABB particle_bounds(center - extent, extent * 2.0f);
            bounds = has_bounds ? bounds.merge(particle_bounds) : particle_bounds;
            has_bounds = true;
        }
        const auto color = p.color_argb;
        colors[i] = {((color >> 16) & 255) / 255.0f, ((color >> 8) & 255) / 255.0f,
                     (color & 255) / 255.0f, p.active ? ((color >> 24) & 255) / 255.0f : 0.0f};
        data[i] = {p.active ? p.size : 0.0f, static_cast<float>(p.atlas_frame),
                   static_cast<float>(i), 2.f * static_cast<int>(p.medium) + (p.custom_triangle ? 1.f : 0.f)};
        if (custom) {
            triangles_ab[i] = {p.triangle[0].x, p.triangle[0].y, p.triangle[1].x, p.triangle[1].y};
            triangles_c[i] = {p.triangle[2].x, p.triangle[2].y, 0, 0};
        }
    }
    system.node->set_visibility_aabb(
        has_bounds ? bounds : godot::AABB({0, 0, 0}, {.001f, .001f, .001f}));
    server_->material_set_param(system.process_material->get_rid(), "slot_position", upload.positions);
    server_->material_set_param(system.process_material->get_rid(), "slot_color", upload.colors);
    server_->material_set_param(system.process_material->get_rid(), "slot_data", upload.data);
    if (custom) {
        server_->material_set_param(system.draw_material->get_rid(), "slot_triangle_ab", upload.triangles_ab);
        server_->material_set_param(system.draw_material->get_rid(), "slot_triangle_c", upload.triangles_c);
    }
    server_->particles_request_process(system.particles);
    return Result::ok;
}
void ServerRenderer::set_particles_visible(bool visible) {
    particles_visible_ = visible;
    for (const auto& [id, system] : particle_systems_)
        system.node->set_visible(visible && !system.reserved);
}
void ServerRenderer::destroy_particles(ParticleSystemHandle handle) {
    const auto found = particle_systems_.find(handle.value);
    if (found == particle_systems_.end())
        return;
    const auto& p = found->second;
    memdelete(p.node);
    particle_systems_.erase(found);
}
void ServerRenderer::destroy_material(MaterialHandle material) {
    material_diffuse_.erase(material.value);
    for (auto it = particle_warmups_.begin(); it != particle_warmups_.end();) {
        if (std::get<1>(it->first) != material.value) {
            ++it;
            continue;
        }
        for (const auto handle : it->second)
            destroy_particles(handle);
        it = particle_warmups_.erase(it);
    }
    material_shader_sources_.erase(material.value);
    const auto found = materials_.find(material.value);
    if (found != materials_.end()) {
        materials_.erase(found);
        surface_settings_.erase(material.value);
        material_textures_.erase(material.value);
        billboard_materials_.erase(material.value);
        chrome_materials_.erase(material.value);
    }

}
void ServerRenderer::destroy_texture(TextureHandle texture) {
    interior_texture_keys_.erase(texture.value);
    texture_sources_.erase(texture.value);
    world_textures_.erase(texture.value);
    textures_.erase(texture.value);
}
} // namespace roadwars
