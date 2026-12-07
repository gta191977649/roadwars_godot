extends Node3D

var shadow_settings: Dictionary = {}
var rays: MeshInstance3D
var ray_material: ShaderMaterial
var camera: Camera3D
var sun: SpotLight3D
var aperture_footprint: Rect2
var aperture_sill: float

func _exit_tree() -> void:
    for mesh in shadow_settings:
        if is_instance_valid(mesh):
            mesh.cast_shadow = shadow_settings[mesh]
    shadow_settings.clear()


# Project the original roof triangles onto the sill plane from the sun position.
# Each texel stores the opening's transmission, including the cutout grille.
func aperture(roof: MeshInstance3D, source: Vector3, sill: float) -> Dictionary:
    var arrays := roof.mesh.surface_get_arrays(0)
    var positions: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
    var indices := PackedInt32Array(range(positions.size())) if arrays[Mesh.ARRAY_INDEX] == null else PackedInt32Array(arrays[Mesh.ARRAY_INDEX])
    var uvs: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
    var art: Texture2D = roof.get_active_material(0).get_shader_parameter("diffuse_map")
    if not art or indices.is_empty(): return {}
    var grille := art.get_image()
    if grille.is_compressed(): grille.decompress()
    var points := PackedVector2Array()
    var weights := PackedFloat32Array()
    var bounds := Rect2()
    for i in positions.size():
        var v := roof.global_transform * positions[i]
        var scale := (sill-source.y)/(v.y-source.y)
        var projected := source+(v-source)*scale
        var xy := Vector2(projected.x,projected.z)
        bounds = Rect2(xy,Vector2.ZERO) if i==0 else bounds.expand(xy)
        points.append(xy)
        weights.append(scale)
    bounds = bounds.grow(.12)
    const SIZE := 128
    var mask := Image.create_empty(SIZE,SIZE,false,Image.FORMAT_L8)
    for i in range(0,indices.size(),3):
        var a := indices[i]
        var b := indices[i+1]
        var c := indices[i+2]
        var u := points[b]-points[a]
        var v := points[c]-points[a]
        var det := u.cross(v)
        if absf(det)<.00001: continue
        var lo := (points[a].min(points[b]).min(points[c])-bounds.position)/bounds.size*SIZE
        var hi := (points[a].max(points[b]).max(points[c])-bounds.position)/bounds.size*SIZE
        for y in range(maxi(0,floori(lo.y)),mini(SIZE,ceili(hi.y))):
            for x in range(maxi(0,floori(lo.x)),mini(SIZE,ceili(hi.x))):
                var q := bounds.position+bounds.size*(Vector2(x,y)+Vector2(.5,.5))/SIZE-points[a]
                var wb := q.cross(v)/det
                var wc := u.cross(q)/det
                var wa := 1.-wb-wc
                if minf(wa,minf(wb,wc))<0.: continue
                wa *= weights[a]
                wb *= weights[b]
                wc *= weights[c]
                var uv := (wa*uvs[a]+wb*uvs[b]+wc*uvs[c])/(wa+wb+wc)
                var alpha := grille.get_pixel(posmod(floori(uv.x*grille.get_width()),grille.get_width()),
                    posmod(floori(uv.y*grille.get_height()),grille.get_height())).a
                mask.set_pixel(x,y,Color(1.-alpha,1.-alpha,1.-alpha))
    mask.generate_mipmaps()
    return {"map":ImageTexture.create_from_image(mask),"bounds":bounds}

func illuminate(roof: MeshInstance3D, stand: Vector3, shader: Shader, view: Camera3D, quality: int) -> void:
    var bounds: AABB = roof.global_transform*roof.get_aabb()
    var centre := bounds.get_center()
    var sill := bounds.position.y
    # The source sits between the skylight and the animated exterior sky sheet.
    var source := centre + Vector3(2.50,2.85,-1.65)
    var target := stand + Vector3(-.70,-.15,.65)
    var opening := aperture(roof,source,sill)
    if opening.is_empty(): return
    sun = SpotLight3D.new()
    sun.name = "ExteriorSun"
    add_child(sun)
    sun.global_position = source
    sun.look_at(target)
    sun.spot_angle = 15.
    sun.spot_angle_attenuation = .82
    sun.spot_range = source.distance_to(stand)+5.
    sun.light_color = Color(1.,.82,.61)
    sun.light_energy = 22.
    sun.shadow_enabled = true
    sun.shadow_bias = .02
    sun.shadow_normal_bias = .06
    # The original roof and its surrounding ceiling are single-sided from inside.
    for node in roof.get_parent().get_parent().find_children("*","MeshInstance3D",true,false):
        if node == roof or (node.get_parent()==roof.get_parent().get_parent() and
                (node.global_transform*node.get_aabb()).position.y>sill-1.):
            shadow_settings[node] = node.cast_shadow
            node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_DOUBLE_SIDED
    camera = view
    ray_material = ShaderMaterial.new()
    ray_material.shader = shader
    ray_material.render_priority = 3
    ray_material.set_shader_parameter("local_source",true)
    ray_material.set_shader_parameter("source_position",source)
    ray_material.set_shader_parameter("sun_color",sun.light_color)
    ray_material.set_shader_parameter("sun_energy",sun.light_energy/8.0)
    ray_material.set_shader_parameter("intensity",.18)
    ray_material.set_shader_parameter("glare",0.0)
    ray_material.set_shader_parameter("lens",0.0)
    ray_material.set_shader_parameter("aperture_map",opening.map)
    var footprint: Rect2 = opening.bounds
    aperture_footprint = footprint
    aperture_sill = sill
    ray_material.set_shader_parameter("aperture_bounds",Vector4(footprint.position.x,footprint.position.y,footprint.size.x,footprint.size.y))
    ray_material.set_shader_parameter("aperture_height",sill)
    var triangle := ArrayMesh.new()
    var arrays := []
    arrays.resize(Mesh.ARRAY_MAX)
    arrays[Mesh.ARRAY_VERTEX] = PackedVector3Array([Vector3(-1,-1,0),Vector3(3,-1,0),Vector3(-1,3,0)])
    triangle.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,arrays)
    rays = MeshInstance3D.new()
    rays.name = "GodRays"
    rays.mesh = triangle
    rays.material_override = ray_material
    rays.layers = 4
    rays.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
    rays.extra_cull_margin = 16384.0
    add_child(rays)
    set_ray_quality(quality)

func set_ray_quality(quality: int) -> void:
    if not rays: return
    rays.visible = quality > 0
    ray_material.set_shader_parameter("ray_samples",64 if quality == 2 else 40)

func _process(_delta: float) -> void:
    if not rays or not is_instance_valid(camera): return
    rays.global_transform = camera.global_transform
    ray_material.set_shader_parameter("sun_dir",camera.global_position.direction_to(sun.global_position))
    ray_material.set_shader_parameter("sun_color",sun.light_color)
    ray_material.set_shader_parameter("sun_energy",sun.light_energy/8.0 if sun.visible else 0.0)
    var bounds := Rect2()
    var size := camera.get_viewport().get_visible_rect().size
    var corners := [aperture_footprint.position,aperture_footprint.end,
        Vector2(aperture_footprint.position.x,aperture_footprint.end.y),
        Vector2(aperture_footprint.end.x,aperture_footprint.position.y)]
    for i in corners.size():
        var point: Vector2 = corners[i]
        var uv := camera.unproject_position(Vector3(point.x,aperture_sill,point.y))/size
        bounds = Rect2(uv,Vector2.ZERO) if i == 0 else bounds.expand(uv)
    ray_material.set_shader_parameter("source_screen_bounds",Vector4(bounds.position.x,bounds.position.y,bounds.end.x,bounds.end.y))
