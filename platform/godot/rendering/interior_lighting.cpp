#include "platform/godot/rendering/coordinate_conversion.hpp"
#include "platform/godot/rendering/server_renderer.hpp"
#include <algorithm>
#include <cmath>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <map>

namespace roadwars {
using namespace godot;
namespace {
struct Face {
    Vector3 a, b, c;
    Vector2 u, v, w;
    int material;
};
struct Surface {
    String name;
    Ref<Image> image;
    Vector3 tint;
    Vector2 filament;
    bool fixture{}, road{};
};
struct Hit {
    float distance;
    int face{-1};
    float u{}, v{};
};
Vector3 linear(Color colour) {
    const auto c = colour.srgb_to_linear();
    return {c.r, c.g, c.b};
}
int bin(float x) { return static_cast<int>(std::floor(x / 16.f)); }
struct Scene {
    std::vector<Face> faces;
    std::vector<Surface> surfaces;
    std::map<std::pair<int, int>, std::vector<int>> bins;
    void insert(Face f) {
        const int id = static_cast<int>(faces.size());
        faces.push_back(f);
        const auto lo = f.a.min(f.b).min(f.c), hi = f.a.max(f.b).max(f.c);
        for (int z = bin(lo.z); z <= bin(hi.z); ++z)
            for (int x = bin(lo.x); x <= bin(hi.x); ++x)
                bins[{x, z}].push_back(id);
    }
    Hit trace(Vector3 p, Vector3 dir, float length) const {
        Hit hit{length};
        const auto end = p + dir * length, lo = p.min(end), hi = p.max(end);
        for (int z = bin(lo.z); z <= bin(hi.z); ++z)
            for (int x = bin(lo.x); x <= bin(hi.x); ++x) {
                auto cell = bins.find({x, z});
                if (cell == bins.end())
                    continue;
                for (int i : cell->second) {
                    auto& f = faces[i];
                    auto e = f.b - f.a, g = f.c - f.a, h = dir.cross(g);
                    float d = e.dot(h);
                    if (std::abs(d) < 1e-6f)
                        continue;
                    auto t = p - f.a;
                    float u = t.dot(h) / d;
                    if (u < 0 || u > 1)
                        continue;
                    auto q = t.cross(e);
                    float v = dir.dot(q) / d;
                    if (v < 0 || u + v > 1)
                        continue;
                    float depth = g.dot(q) / d;
                    if (depth > .025f && depth < hit.distance)
                        hit = {depth, i, u, v};
                }
            }
        return hit;
    }
    Vector3 albedo(const Hit& hit) const {
        const auto& f = faces[hit.face];
        const auto& s = surfaces[f.material];
        if (s.image.is_null())
            return s.tint;
        auto uv = f.u + (f.v - f.u) * hit.u + (f.w - f.u) * hit.v;
        int x = int((uv.x - std::floor(uv.x)) * s.image->get_width()) % s.image->get_width();
        int y = int((uv.y - std::floor(uv.y)) * s.image->get_height()) % s.image->get_height();
        return linear(s.image->get_pixel(x, y)) * s.tint;
    }
    bool visible(Vector3 a, Vector3 b) const {
        float d = a.distance_to(b);
        return d < .12f || trace(a, (b - a) / d, d - .09f).face < 0;
    }
};
// These tiles contain a real luminaire or a painted local pool in the installed art.
bool fixture_tile(const String& name, const std::string& track) {
    if (name == "tunwall.bmp")
        return track == "dark forest" || track == "frozen valley";
    return name == "tuncell.bmp" || name == "litebulb.bmp" || name == "subwayceillit.bmp" ||
           name == "statceil.bmp" || name == "tunlwall.bmp" || name == "mettun2.bmp" ||
           name == "tunwallshad.bmp" || name == "tuncel.bmp";
}
Vector2 bright_centre(const Ref<Image>& image) {
    float peak = 0;
    for (int y = 0; y < image->get_height(); y += 2)
        for (int x = 0; x < image->get_width(); x += 2)
            peak = std::max(peak, image->get_pixel(x, y).get_luminance());
    Vector2 centre;
    float weight = 0;
    for (int y = 0; y < image->get_height(); y += 2)
        for (int x = 0; x < image->get_width(); x += 2) {
            float w = std::max(0.f, image->get_pixel(x, y).get_luminance() - .78f * peak);
            centre += Vector2(x + .5f, y + .5f) * w;
            weight += w;
        }
    return weight > 0 ? centre / weight / Vector2(image->get_width(), image->get_height())
                      : Vector2(.5, .5);
}
} // namespace

uint64_t ServerRenderer::interior_hash(uint64_t hash, const void* data, size_t length) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < length; ++i)
        hash = (hash ^ bytes[i]) * 1099511628211ULL;
    return hash;
}

void ServerRenderer::prepare_garage_lighting(std::span<const InstanceHandle> parts, Vec3 anchor,
                                             int variant, std::string_view character) {
    if (parts.empty() || variant < 0 || variant > 6 ||
        graphics_settings_.pipeline != GraphicsPipeline::enhanced ||
        DisplayServer::get_singleton()->get_name() == "headless")
        return;
    auto& bake = interiors_[parts.front().value];
    const auto p = original_coordinates_ ? original_to_godot(anchor) : anchor;
    bake.focus = {p.x, p.y, p.z};
    bake.variant = variant;
    bake.label = variant ? "store-" + std::to_string(variant) : "garage-" + std::string(character);
    bake_interior(bake, parts);
}
void ServerRenderer::show_garage_lighting(InstanceHandle owner, bool visible) {
    auto it = interiors_.find(owner.value);
    if (it == interiors_.end())
        return;
    if (visible)
        activate_interior(&it->second);
    else if (active_interior_ == &it->second)
        activate_interior(nullptr);
}

bool ServerRenderer::restore_interior(InteriorBake& bake, const String& path) {
    if (!FileAccess::file_exists(path))
        return false;
    auto file = FileAccess::open(path, FileAccess::READ);
    if (file.is_null() || file->get_length() > 96 * 1024 * 1024)
        return false;
    auto data = file->get_var(false);
    if (data.get_type() != Variant::DICTIONARY)
        return false;
    Dictionary d = data;
    PackedVector4Array entries = d.get("lights", Variant());
    if (entries.size() % 3 || entries.size() > 3 * 8192)
        return false;
    if (entries.is_empty())
        return d.has("empty");
    const int count = entries.size() / 3;
    Vector2i size = d.get("size", Vector2i());
    if (size.x < 1 || size.y < 1 || size.x > 514 || size.y > 514)
        return false;
    PackedByteArray grid = d.get("grid", Variant()), field = d.get("field", Variant()),
                    room = d.get("room", Variant());
    int height = (count + 15) / 16 * 6;
    if (grid.size() != 16 * size.x * size.y || field.size() != 16 * 400 * height ||
        (bake.variant >= 0 && room.size() != 64 * 32 * 8))
        return false;
    bake.bounds = d.get("bounds", Vector4());
    for (int i = 0; i < entries.size(); i += 3) {
        auto a = entries[i], b = entries[i + 1], c = entries[i + 2];
        if (!a.is_finite() || !b.is_finite() || !c.is_finite() || a.w <= 0 || a.w > 100) {
            bake.lamps.clear();
            return false;
        }
        bake.lamps.push_back(
            {{a.x, a.y, a.z}, {b.x, b.y, b.z}, {c.x, c.y, c.z}, a.w, b.w});
    }
    bake.grid = ImageTexture::create_from_image(
        Image::create_from_data(size.x, size.y, false, Image::FORMAT_RGBAF, grid));
    bake.probes = ImageTexture::create_from_image(
        Image::create_from_data(400, height, false, Image::FORMAT_RGBAF, field));
    if (bake.variant >= 0) {
        auto image = Image::create_from_data(64, 32, false, Image::FORMAT_RGBAH, room);
        image->generate_mipmaps();
        bake.reflection = ImageTexture::create_from_image(image);
    }
    return true;
}

void ServerRenderer::bake_interior(InteriorBake& bake, std::span<const InstanceHandle> parts) {
    const auto start = Time::get_singleton()->get_ticks_msec();
    const bool garage = bake.variant >= 0;
    Scene scene;
    std::map<uint64_t, int> surfaces;
    std::vector<Vector3> room_fixtures;
    uint64_t hash = interior_hash(1469598103934665603ULL, bake.label.data(), bake.label.size());
    hash = interior_hash(hash, &bake.focus, sizeof(bake.focus));
    if (garage) {
        auto dir = light_->get_transform().basis.get_column(2);
        hash = interior_hash(hash, &dir, sizeof(dir));
    }
    for (auto id : parts) {
        auto mesh = bridge_.model(id).mesh.value;
        auto key = interior_mesh_keys_.find(mesh);
        if (key == interior_mesh_keys_.end())
            continue;
        auto mat = mesh_materials_.at(mesh);
        const auto& settings = surface_settings_.at(mat);
        auto pose = instances_.at(id.value)->get_global_transform();
        hash = interior_hash(hash, &key->second, sizeof(key->second));
        hash = interior_hash(hash, &pose, sizeof(pose));
        hash = interior_hash(hash, settings.texture_name.data(), settings.texture_name.size());
        hash = interior_hash(hash, settings.color.data(), sizeof(settings.color));
        const int flags =
            int(settings.alpha_mode) * 4 + int(settings.depth_test) * 2 + int(settings.billboard_y);
        hash = interior_hash(hash, &flags, sizeof(flags));
        if (auto tex = material_diffuse_.find(mat); tex != material_diffuse_.end()) {
            auto [t, inserted] = interior_texture_keys_.try_emplace(tex->second);
            if (inserted) {
                auto im = texture_sources_.at(tex->second);
                auto bytes = im->get_data();
                auto width = im->get_width();
                t->second = interior_hash(interior_hash(0, &width, sizeof(width)), bytes.ptr(),
                                          bytes.size());
            }
            hash = interior_hash(hash, &t->second, sizeof(t->second));
        }
    }
    const String folder = "user://interior_lighting";
    DirAccess::make_dir_recursive_absolute(folder);
    const String file =
        folder.path_join(String(garage ? "b6-" : "b8-") + String::num_uint64(hash, 16) + String(".bin"));
    const bool profile = OS::get_singleton()->get_cmdline_user_args().has("--interior-profile");
    if (restore_interior(bake, file)) {
        if (profile)
            UtilityFunctions::print(
                "INTERIOR_BAKE ", String::utf8(bake.label.c_str()), " lamps=", bake.lamps.size(),
                " cached=true ms=", Time::get_singleton()->get_ticks_msec() - start);
        return;
    }
    auto save = [&](const Dictionary& data) {
        const String tmp = file + String(".") +
                           String::num_int64(OS::get_singleton()->get_process_id()) +
                           String(".tmp");
        auto output = FileAccess::open(tmp, FileAccess::WRITE);
        if (output.is_valid()) {
            output->store_var(data, false);
            output->close();
            if (DirAccess::rename_absolute(tmp, file) != OK)
                DirAccess::remove_absolute(tmp);
        }
    };
    for (auto id : parts) {
        const auto item = mesh_materials_.find(bridge_.model(id).mesh.value);
        if (item == mesh_materials_.end())
            continue;
        const auto& settings = surface_settings_.at(item->second);
        if (garage &&
            String::utf8(settings.texture_name.c_str()).get_file().to_lower() == "xxhlit.bmp") {
            auto* m = instances_.at(id.value);
            room_fixtures.push_back(m->get_global_transform().xform(m->get_aabb().get_center()));
            continue;
        }
        if ((!garage && !settings.texture_name.starts_with("Tracks/")) || settings.billboard_y ||
            !settings.depth_test || settings.alpha_mode == AlphaMode::additive)
            continue;
        auto [s, inserted] = surfaces.try_emplace(item->second, int(scene.surfaces.size()));
        if (inserted) {
            Surface surface;
            surface.name = String::utf8(settings.texture_name.c_str()).get_file().to_lower();
            if (auto t = material_diffuse_.find(item->second); t != material_diffuse_.end())
                surface.image = texture_sources_.at(t->second);
            surface.tint = {settings.color[0], settings.color[1], settings.color[2]};
            surface.fixture =
                !garage && fixture_tile(surface.name, bake.label) && surface.image.is_valid();
            if (surface.fixture)
                surface.filament = bright_centre(surface.image);
            surface.road = surface.name.contains("road") || surface.name.contains("tunrd") ||
                           surface.name.contains("tunfl") || surface.name.contains("minefl") ||
                           surface.name.contains("track") || surface.name.contains("asphalt") ||
                           surface.name.contains("statfl") || surface.name.contains("subwayfl");
            scene.surfaces.push_back(surface);
        }
        auto* model = instances_.at(id.value);
        auto arrays = model->get_mesh()->surface_get_arrays(0);
        PackedVector3Array v = arrays[Mesh::ARRAY_VERTEX];
        PackedVector2Array uv = arrays[Mesh::ARRAY_TEX_UV];
        PackedInt32Array ix = arrays[Mesh::ARRAY_INDEX];
        auto pose = model->get_global_transform();
        for (int i = 0; i + 2 < ix.size(); i += 3) {
            const int a = ix[i], b = ix[i + 1], c = ix[i + 2];
            Face f{pose.xform(v[a]), pose.xform(v[b]), pose.xform(v[c]), uv[a], uv[b], uv[c],
                   s->second};
            scene.insert(f);
        }
    }
    if (scene.faces.empty())
        return;
    auto add = [&](Vector3 p, Vector3 col, float range, float energy, float spacing,
                   Vector3 direction) {
        for (const auto& light : bake.lamps)
            if (p.distance_squared_to(light.point) < spacing * spacing)
                return;
        bake.lamps.push_back({p, col, direction.normalized(), range, energy});
    };
    if (garage) {
        // Positions are relative to the actual car stand or product mount. The room's
        // original directional setup determines the side from which the key enters.
        auto f = bake.focus;
        auto axis = light_->get_transform().basis.get_column(2);
        axis.y = 0;
        axis = axis.length_squared() > .01f ? axis.normalized() : Vector3(0, 0, 1);
        auto side = Vector3(0, 1, 0).cross(axis);
        const bool store = bake.variant != 0, neutral = bake.variant == 6;
        const float span = store ? 2.2f : 4.2f;
        auto place = [&](Vector3 offset, Vector3 colour, float energy) {
            auto target = f + Vector3(0, .5f, 0);
            auto dir = offset.normalized();
            auto hit = scene.trace(target, dir, offset.length() + .2f);
            auto dist = hit.face < 0 ? offset.length() : std::max(.35f, hit.distance - .24f);
            add(target + dir * dist, colour, span * 3.3f, energy, .2f, -dir);
        };
        // Shape the key around the visible product. Ratios are in stand-relative units.
        struct Rig {
            float side, front, height, key, fill, rim;
        };
        constexpr Rig rigs[]{
            {.76f, .63f, .92f, 7.3f, 3.8f, 5.5f},  // car body and roof
            {.93f, .36f, .49f, 2.4f, .72f, 1.4f},   // tire tread
            {.58f, .67f, .85f, 2.1f, 1.0f, 1.2f},   // transmission components
            {-.82f, .62f, .70f, 2.1f, .80f, 1.5f},  // weapon silhouette
            {.89f, .49f, .57f, 2.0f, .85f, 1.3f},   // panel edges
            {.44f, .78f, 1.12f, 2.2f, 1.15f, .85f}, // service bay
            {.66f, .78f, 1.0f, 1.65f, 1.05f, .95f}, // neutral colour inspection
        };
        const auto& rig = rigs[bake.variant];
        place((side * rig.side + axis * rig.front + Vector3(0, rig.height, 0)) * span,
              neutral ? Vector3(1, .98f, .96f) : Vector3(1, .89f, .77f), rig.key);
        place((-side * .86f + Vector3(0, .78f, 0)) * span,
              neutral ? Vector3(.96f, .98f, 1) : Vector3(.70f, .80f, 1), rig.fill);
        place((-axis + Vector3(0, .87f, 0)) * span, Vector3(.92f, .96f, 1), rig.rim);
        for (auto p : room_fixtures) {
            auto dir = (f + Vector3(0, .3f, 0) - p).normalized();
            add(p + dir * .22f, Vector3(.98f, .88f, .72f), 9.f, store ? 1.6f : 2.6f, 1.3f, dir);
        }
    } else {
        for (auto& f : scene.faces) {
            auto& s = scene.surfaces[f.material];
            if (!s.fixture)
                continue;
            auto a = f.v - f.u, b = f.w - f.u;
            float det = a.cross(b);
            if (std::abs(det) < 1e-6f)
                continue;
            auto lo = f.u.min(f.v).min(f.w) - s.filament, hi = f.u.max(f.v).max(f.w) - s.filament;
            if (hi.x - lo.x > 128 || hi.y - lo.y > 128)
                continue;
            const auto face_normal = (f.b - f.a).cross(f.c - f.a).normalized();
            auto emission = linear(s.image->get_pixel(int(s.filament.x * s.image->get_width()),
                                                      int(s.filament.y * s.image->get_height())));
            emission = emission / std::max(.01f, std::max({emission.x, emission.y, emission.z}));
            auto colour = Vector3(.90f, .76f, .56f).lerp(emission, .63f);
            for (int y = int(std::ceil(lo.y)); y <= int(std::floor(hi.y)); ++y)
                for (int x = int(std::ceil(lo.x)); x <= int(std::floor(hi.x)); ++x) {
                    auto t = s.filament + Vector2(x, y) - f.u;
                    float u = t.cross(b) / det, v = a.cross(t) / det;
                    if (u < -.001f || v < -.001f || u + v > 1.001f)
                        continue;
                    auto p = f.a + (f.b - f.a) * u + (f.c - f.a) * v;
                    // Choose the open side of the wall, or the underside of a ceiling.
                    auto normal = face_normal;
                    if (std::abs(normal.y) > .65f) {
                        if (normal.y > 0)
                            normal = -normal;
                    } else {
                        const auto inside = [&](Vector3 side) {
                            auto probe = p + side * 2.f;
                            auto floor = scene.trace(probe, Vector3(0, -1, 0), 12.f);
                            auto roof = scene.trace(probe, Vector3(0, 1, 0), 10.f);
                            return (floor.face >= 0 ? 1 : 0) + (roof.face >= 0 ? 2 : 0) +
                                   (floor.face >= 0 &&
                                            scene.surfaces[scene.faces[floor.face].material].road
                                        ? 4
                                        : 0);
                        };
                        if (inside(-normal) >= inside(normal))
                            normal = -normal;
                    }
                    add(p + normal * .32f, colour, 18.f, 14.f, 2.4f, normal + Vector3(0, -1.1f, 0));
                }
        }
    }
    if (bake.lamps.empty()) {
        Dictionary data;
        data["empty"] = true;
        data["lights"] = PackedVector4Array();
        save(data);
        if (profile)
            UtilityFunctions::print(
                "INTERIOR_BAKE ", String::utf8(bake.label.c_str()),
                " lamps=0 cached=false ms=", Time::get_singleton()->get_ticks_msec() - start);
        return;
    }
    const int count = int(bake.lamps.size());
    Vector2 lo(1e20f, 1e20f), hi(-1e20f, -1e20f);
    for (const auto& lamp : bake.lamps) {
        const Vector2 p(lamp.point.x, lamp.point.z), r(lamp.range, lamp.range);
        lo = lo.min(p - r);
        hi = hi.max(p + r);
    }
    float cell = std::max({garage ? .8f : 3.f, (hi.x - lo.x) / 512.f, (hi.y - lo.y) / 512.f});
    int nx = int(std::ceil((hi.x - lo.x) / cell)) + 1,
        nz = int(std::ceil((hi.y - lo.y) / cell)) + 1;
    bake.bounds = {lo.x, lo.y, 1.f / (nx * cell), 1.f / (nz * cell)};
    auto grid = Image::create_empty(nx, nz, false, Image::FORMAT_RGBAF);
    std::vector<std::array<std::pair<float, int>, 4>> nearby(nx * nz);
    for (int i = 0; i < count; ++i) {
        auto& lamp = bake.lamps[i];
        auto xy = (Vector2(lamp.point.x, lamp.point.z) - lo) / cell;
        int r = int(std::ceil(lamp.range / cell)) + 1;
        for (int z = std::max(0, int(xy.y) - r); z <= std::min(nz - 1, int(xy.y) + r); ++z)
            for (int x = std::max(0, int(xy.x) - r); x <= std::min(nx - 1, int(xy.x) + r); ++x) {
                float ds = Vector2(x + .5f - xy.x, z + .5f - xy.y).length_squared() * cell * cell;
                if (ds > std::pow(lamp.range + cell, 2))
                    continue;
                auto entry = std::make_pair(lamp.energy / (1 + ds), i + 1);
                for (auto& slot : nearby[z * nx + x])
                    if (entry.first > slot.first)
                        std::swap(entry, slot);
            }
    }
    for (int i = 0; i < nx * nz; ++i) {
        auto& n = nearby[i];
        grid->set_pixel(i % nx, i / nx, Color(n[0].second, n[1].second, n[2].second, n[3].second));
    }
    bake.grid = ImageTexture::create_from_image(grid);
    const int width = 400, height = ((count + 15) / 16) * 6;
    Ref<Image> probes, reflection;
    {
        probes = Image::create_empty(width, height, false, Image::FORMAT_RGBAF);
        for (int i = 0; i < count; ++i) {
            auto& l = bake.lamps[i];
            int tx = (i % 16) * 25, ty = (i / 16) * 6;
            probes->set_pixel(tx, ty, Color(l.point.x, l.point.y, l.point.z, l.range));
            probes->set_pixel(tx + 1, ty, Color(l.colour.x, l.colour.y, l.colour.z, l.energy));
            probes->set_pixel(tx + 2, ty, Color(l.direction.x, l.direction.y, l.direction.z, .24f));
            struct Bounce {
                Vector3 p, n, radiance;
            };
            std::vector<Bounce> bounces;
            for (int k = 0; k < 24; ++k) {
                float y = 1.f - (k + .5f) / 12.f, r = std::sqrt(1.f - y * y);
                Vector3 ray(r * std::cos(k * 2.399963f), y, r * std::sin(k * 2.399963f));
                const float beam = std::clamp((l.direction.dot(ray) - .24f) / .76f, 0.f, 1.f);
                if (beam <= 0)
                    continue;
                auto h = scene.trace(l.point, ray, l.range);
                if (h.face < 0)
                    continue;
                auto& f = scene.faces[h.face];
                auto n = (f.b - f.a).cross(f.c - f.a).normalized();
                if (n.dot(ray) > 0)
                    n = -n;
                auto point = l.point + ray * h.distance + n * .12f;
                auto bounced =
                    scene.albedo(h) * l.colour * (beam * l.energy * std::abs(n.dot(ray)) / 24.f);
                bounces.push_back({point, n, bounced});
            }
            for (int y = 0; y < 5; ++y)
                for (int z = 0; z < 5; ++z)
                    for (int x = 0; x < 5; ++x) {
                        auto p = l.point + Vector3(x - 2, y - 2, z - 2) * (l.range * .5f);
                        Vector3 indirect;
                        for (auto& b : bounces) {
                            auto d = p - b.p;
                            float gain = b.n.dot(d.normalized()) / (1.f + d.length_squared());
                            if (gain > .001f && scene.visible(b.p, p))
                                indirect += b.radiance * gain;
                        }
                        probes->set_pixel(tx + y * 5 + x, ty + 1 + z,
                                          Color(indirect.x, indirect.y, indirect.z,
                                                scene.visible(l.point, p) ? 1.f : 0.f));
                    }
        }
        if (garage) {
            reflection = Image::create_empty(64, 32, false, Image::FORMAT_RGBAH);
            const auto eye = bake.focus + Vector3(0, .9f, 0);
            for (int y = 0; y < 32; ++y)
                for (int x = 0; x < 64; ++x) {
                    float theta = (y + .5f) * 3.141593f / 32.f,
                          phi = ((x + .5f) / 64.f - .5f) * 6.283185f;
                    Vector3 ray(std::sin(theta) * std::cos(phi), std::cos(theta),
                                std::sin(theta) * std::sin(phi));
                    auto h = scene.trace(eye, ray, 35);
                    Vector3 c(.065f, .065f, .07f);
                    if (h.face >= 0) {
                        const auto& f = scene.faces[h.face];
                        auto n = (f.b - f.a).cross(f.c - f.a).normalized();
                        if (n.dot(ray) > 0)
                            n = -n;
                        auto p = eye + ray * h.distance + n * .10f;
                        Vector3 light(.25f, .25f, .25f);
                        for (const auto& l : bake.lamps) {
                            auto d = l.point - p;
                            float beam = std::clamp(
                                (-l.direction.dot(d.normalized()) - .24f) / .76f, 0.f, 1.f);
                            if (beam > 0 && scene.visible(p, l.point))
                                light += l.colour *
                                         (beam * l.energy * std::max(0.f, n.dot(d.normalized())) /
                                          (1.f + d.length_squared()));
                        }
                        c = scene.albedo(h) * light;
                    }
                    reflection->set_pixel(x, y, Color(c.x, c.y, c.z));
                }
        }
        Dictionary data;
        PackedVector4Array entries;
        for (const auto& l : bake.lamps) {
            entries.push_back({l.point.x, l.point.y, l.point.z, l.range});
            entries.push_back({l.colour.x, l.colour.y, l.colour.z, l.energy});
            entries.push_back({l.direction.x, l.direction.y, l.direction.z, 0.f});
        }
        data["lights"] = entries;
        data["bounds"] = bake.bounds;
        data["size"] = Vector2i(nx, nz);
        data["grid"] = grid->get_data();
        data["field"] = probes->get_data();
        data["room"] = garage ? reflection->get_data() : PackedByteArray();
        save(data);
    }
    bake.probes = ImageTexture::create_from_image(probes);
    if (reflection.is_valid()) {
        reflection->generate_mipmaps();
        bake.reflection = ImageTexture::create_from_image(reflection);
    }
    if (profile)
        UtilityFunctions::print("INTERIOR_BAKE ", String::utf8(bake.label.c_str()),
                                " lamps=", count, " cached=false",
                                " ms=", Time::get_singleton()->get_ticks_msec() - start);
}

void ServerRenderer::bind_interior(const Ref<ShaderMaterial>& mat) const {
    const bool ready = active_interior_ && active_interior_->probes.is_valid();
    mat->set_shader_parameter("interior_lit", ready);
    mat->set_shader_parameter("room_reflections", ready && active_interior_->reflection.is_valid());
    if (ready) {
        mat->set_shader_parameter("interior_bounds", active_interior_->bounds);
        mat->set_shader_parameter("interior_grid", active_interior_->grid);
        mat->set_shader_parameter("interior_probes", active_interior_->probes);
        mat->set_shader_parameter("interior_live", lamp_state_texture_);
        mat->set_shader_parameter("interior_room", active_interior_->reflection);
    } else {
        for (auto param : {"interior_grid", "interior_probes", "interior_live", "interior_room"})
            mat->set_shader_parameter(param, Variant());
    }
}
void ServerRenderer::activate_interior(InteriorBake* next) {
    if (next && next->probes.is_null())
        next = nullptr;
    if (next == active_interior_)
        return;
    const bool old_room = active_interior_ && active_interior_->variant >= 0;
    if (interior_rig_) {
        memdelete(interior_rig_);
        interior_rig_ = nullptr;
    }
    interior_lamps_.clear();
    active_lamps_.clear();
    lamp_state_texture_.unref();
    lamp_state_.unref();
    active_interior_ = next;
    if (old_room && environment_.is_valid()) {
        reset_classic_environment();
        if (!classic_active())
            configure_scene(scene_settings_);
    }
    if (next) {
        interior_rig_ = bridge_.create_node<Node3D>("InteriorLighting");
        const int count = int(next->lamps.size());
        lamp_state_ = Image::create_empty(256, (count + 255) / 256, false, Image::FORMAT_L8);
        lamp_state_texture_ = ImageTexture::create_from_image(lamp_state_);
        const bool cinematic = graphics_settings_.enhanced.shadows >= 2;
        const int budget =
            std::min(count, next->variant >= 0 ? (cinematic ? 4 : 2) : (cinematic ? 10 : 6));
        for (int i = 0; i < budget; ++i) {
            auto* lamp = bridge_.create_node<SpotLight3D>("InteriorLamp", interior_rig_);
            lamp->set_shadow(next->variant < 0 || i == 0 || (cinematic && i == 1));
            lamp->set_param(Light3D::PARAM_VOLUMETRIC_FOG_ENERGY, .12f);
            lamp->set_param(Light3D::PARAM_SHADOW_BIAS, .035f);
            lamp->hide();
            interior_lamps_.push_back(lamp);
        }
        if (next->variant >= 0) {
            const bool forward = server_->get_current_rendering_method() == "forward_plus";
            environment_->set_tonemapper(Environment::TONE_MAPPER_ACES);
            environment_->set_tonemap_exposure(1.f);
            environment_->set_fog_enabled(false);
            environment_->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
            environment_->set_ambient_light_color(Color(.63f, .65f, .70f));
            environment_->set_ambient_light_energy(.70f);
            if (forward) {
                environment_->set_ssao_enabled(cinematic);
                environment_->set_ssao_radius(.52f);
                environment_->set_ssao_intensity(1.1f);
            }
            light_->set_param(Light3D::PARAM_ENERGY, .42f);
            light_->set_shadow(false);
            light_->set_param(Light3D::PARAM_SHADOW_MAX_DISTANCE, 28.f);
        }
        position_interior_lamps(camera_pose_.current.origin);
    }
    for (auto& [id, mat] : materials_)
        bind_interior(mat);
    for (auto& [id, entry] : instance_color_materials_)
        bind_interior(entry.material);
}
void ServerRenderer::position_interior_lamps(const Vector3& eye) {
    const auto& bake = *active_interior_;
    const float draw_distance = graphics_settings_.enhanced.shadows >= 2 ? 116.f : 84.f;
    std::vector<std::pair<float, int>> ranks;
    for (int i = 0; i < int(bake.lamps.size()); ++i) {
        const auto& l = bake.lamps[i];
        float d = eye.distance_squared_to(l.point);
        if (bake.variant >= 0 || d < draw_distance * draw_distance)
            ranks.emplace_back(bake.variant >= 0 ? float(i) : d, i);
    }
    const auto n = std::min(ranks.size(), interior_lamps_.size());
    std::partial_sort(ranks.begin(), ranks.begin() + n, ranks.end());
    // Crossfade the last live source against baked direct lighting as the pool changes.
    const float cutoff = ranks.size() > n
                             ? std::sqrt(std::min_element(ranks.begin() + n, ranks.end())->first)
                             : draw_distance;
    std::vector<int> state;
    for (size_t i = 0; i < n; ++i) {
        float fade = bake.variant >= 0
                         ? 1.f
                         : std::clamp((cutoff - std::sqrt(ranks[i].first)) / 14.f, 0.f, 1.f);
        fade = fade * fade * (3.f - 2.f * fade);
        state.push_back(ranks[i].second * 256 + int(fade * 255 + .5f));
    }
    if (state == active_lamps_)
        return;
    lamp_state_->fill(Color(0, 0, 0));
    for (size_t i = 0; i < interior_lamps_.size(); ++i) {
        auto* lamp = interior_lamps_[i];
        if (i >= n) {
            lamp->hide();
            continue;
        }
        const auto index = state[i] / 256;
        const float fade = (state[i] % 256) / 255.f;
        const auto& l = bake.lamps[index];
        lamp_state_->set_pixel(index % 256, index / 256, Color(fade, 0, 0));
        lamp->set_position(l.point);
        auto up = std::abs(l.direction.y) > .98f ? Vector3(1, 0, 0) : Vector3(0, 1, 0);
        lamp->set_basis(Basis::looking_at(l.direction, up));
        lamp->set_param(Light3D::PARAM_SPOT_ANGLE, 76.f);
        lamp->set_param(Light3D::PARAM_SPOT_ATTENUATION, 1.f);
        lamp->set_color(Color(l.colour.x, l.colour.y, l.colour.z).linear_to_srgb());
        lamp->set_param(Light3D::PARAM_RANGE, l.range);
        lamp->set_param(Light3D::PARAM_SPECULAR, bake.variant < 0 ? .40f : 1.f);
        lamp->set_param(Light3D::PARAM_ENERGY, l.energy * fade);
        lamp->set_visible(fade > 0);
    }
    active_lamps_ = std::move(state);
    lamp_state_texture_->update(lamp_state_);
}
} // namespace roadwars
