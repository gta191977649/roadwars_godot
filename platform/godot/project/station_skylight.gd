extends Node3D

const RayShader := preload("res://station_skylight.gdshader")
var enabled := true
var ray_quality := 1
var camera: Camera3D
var sun: DirectionalLight3D
var openings: Array[Dictionary] = []
var materials: Dictionary = {}
var active := -2
var direction := Vector3.UP
var last_direction := Vector3.ZERO

func register_material(mat: ShaderMaterial) -> void:
    if not "station_skylight_map" in mat.shader.code: return
    materials[mat.get_instance_id()] = weakref(mat)
    if active >= 0: _bind(mat,openings[active])
    var next := mat.next_pass as ShaderMaterial
    if next: register_material(next)

func _bind(mat: ShaderMaterial, opening: Dictionary) -> void:
    mat.set_shader_parameter("station_skylight_enabled",enabled)
    mat.set_shader_parameter("station_skylight_map",opening.map)
    mat.set_shader_parameter("station_skylight_bounds",opening.footprint)
    mat.set_shader_parameter("station_skylight_top",opening.top)
    mat.set_shader_parameter("station_skylight_sun",direction)

func initialize(view: Camera3D, source: DirectionalLight3D, quality: int) -> void:
    camera = view
    sun = source
    ray_quality = quality
    direction = sun.global_basis.z.normalized()
    for roof in get_tree().get_nodes_in_group("station_glass_roofs"):
        var opening := aperture(roof)
        if opening.is_empty(): continue
        var volume := MeshInstance3D.new()
        volume.name = "WindowGodRays"
        var box := BoxMesh.new()
        var bounds: AABB = roof.global_transform*roof.get_aabb()
        var floor_y := bounds.position.y-11.
        var size := bounds.size+Vector3(20,11,20)
        box.size = size
        volume.mesh = box
        volume.position = Vector3(bounds.get_center().x,(bounds.end.y+floor_y)*.5,bounds.get_center().z)
        volume.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
        var mat := ShaderMaterial.new()
        mat.shader = RayShader
        mat.set_shader_parameter("half_size",size*.5)
        mat.set_shader_parameter("opening_map",opening.map)
        mat.set_shader_parameter("opening_bounds",opening.footprint)
        mat.set_shader_parameter("opening_top",opening.top)
        volume.material_override = mat
        volume.hide()
        add_child(volume,true)
        opening["volume"] = volume
        opening["material"] = mat
        opening["bounds"] = bounds
        opening["roof"] = roof
        opening["sun_direction"] = direction
        openings.append(opening)
    for mesh in get_parent().find_children("*","MeshInstance3D",true,false):
        if not mesh.mesh: continue
        var mat := mesh.get_active_material(0) as ShaderMaterial
        if mat: register_material(mat)
    set_process(true)
    _process(0.)

# Bake the real pitched roof's height, original grille transmission and exterior
# visibility. This map is static for a geometry/texture/sun-direction combination.
func aperture(roof: MeshInstance3D) -> Dictionary:
    var arrays: Array = roof.mesh.surface_get_arrays(0)
    var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
    var uv: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
    var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
    var art: Image = roof.get_active_material(0).get_shader_parameter("diffuse_map").get_image()
    if art.is_compressed(): art.decompress()
    var bounds: AABB = roof.global_transform*roof.get_aabb()
    # Test the exterior against real opaque geometry; no light passes through a
    # second roof or scenery merely because the station material depicts glass.
    var blockers: Array[Dictionary] = []
    for mesh in get_parent().find_children("*","MeshInstance3D",true,false):
        if not mesh.mesh or mesh.is_in_group("station_glass_roofs"): continue
        var box: AABB = mesh.global_transform*mesh.get_aabb()
        if box.end.y<bounds.position.y or not box.intersects(bounds.grow(80.)): continue
        var mat := mesh.get_active_material(0) as ShaderMaterial
        if not mat or "blend_add" in mat.shader.code or "depth_test_disabled" in mat.shader.code: continue
        var points: Array = mesh.mesh.surface_get_arrays(0)
        var source_vertices: PackedVector3Array = points[Mesh.ARRAY_VERTEX]
        var source_indices: PackedInt32Array = points[Mesh.ARRAY_INDEX]
        var triangles := PackedVector3Array()
        for index in source_indices: triangles.append(mesh.global_transform*source_vertices[index])
        blockers.append({"bounds":box,"triangles":triangles})
    var hash_context := HashingContext.new()
    hash_context.start(HashingContext.HASH_SHA256)
    hash_context.update(var_to_bytes([roof.global_transform,vertices,uv,indices,direction,blockers]))
    hash_context.update(art.get_data())
    var key := hash_context.finish().hex_encode()
    var folder := "user://station_skylight/"
    DirAccess.make_dir_recursive_absolute(folder)
    var path := folder+"g1-"+key+".bin"
    var footprint := Vector4(bounds.position.x-.1,bounds.position.z-.1,bounds.size.x+.2,bounds.size.z+.2)
    var width := clampi(ceili(footprint.z*8.),32,512)
    var height := clampi(ceili(footprint.w*8.),32,512)
    if FileAccess.file_exists(path):
        var file := FileAccess.open(path,FileAccess.READ)
        if file and file.get_length()<5*1024*1024:
            var data = file.get_var(false)
            if data is PackedByteArray and data.size()==width*height*16:
                print("STATION_APERTURE cached=true ",roof.get_path())
                return {"map":ImageTexture.create_from_image(Image.create_from_data(width,height,false,Image.FORMAT_RGBAF,data)),"footprint":footprint,"top":bounds.end.y}
    var image := Image.create_empty(width,height,false,Image.FORMAT_RGBAF)
    for i in range(0,indices.size(),3):
        var a := indices[i]
        var b := indices[i+1]
        var c := indices[i+2]
        var va: Vector3 = roof.global_transform*vertices[a]
        var vb: Vector3 = roof.global_transform*vertices[b]
        var vc: Vector3 = roof.global_transform*vertices[c]
        var pa := Vector2(va.x,va.z)
        var pb := Vector2(vb.x,vb.z)
        var pc := Vector2(vc.x,vc.z)
        var e := pb-pa
        var f := pc-pa
        var det := e.cross(f)
        if absf(det)<.00001: continue
        var scale := Vector2(width,height)/Vector2(footprint.z,footprint.w)
        var lo := (pa.min(pb).min(pc)-Vector2(footprint.x,footprint.y))*scale
        var hi := (pa.max(pb).max(pc)-Vector2(footprint.x,footprint.y))*scale
        for y in range(maxi(0,floori(lo.y)),mini(height,ceili(hi.y))):
            for x in range(maxi(0,floori(lo.x)),mini(width,ceili(hi.x))):
                var point := Vector2(footprint.x,footprint.y)+(Vector2(x,y)+Vector2(.5,.5))/scale
                var q := point-pa
                var u := q.cross(f)/det
                var v := e.cross(q)/det
                if u<0 or v<0 or u+v>1: continue
                var tex := uv[a]+(uv[b]-uv[a])*u+(uv[c]-uv[a])*v
                var colour := art.get_pixel(posmod(floori(tex.x*art.get_width()),art.get_width()),posmod(floori(tex.y*art.get_height()),art.get_height())).srgb_to_linear()
                var pane := smoothstep(.025,.13,colour.get_luminance())
                image.set_pixel(x,y,Color(pane*.58,va.y+(vb.y-va.y)*u+(vc.y-va.y)*v,1,1))
    var visibility := Image.create_empty(24,24,false,Image.FORMAT_L8)
    visibility.fill(Color.WHITE)
    for y in 24:
        for x in 24:
            var sample := image.get_pixel(mini(width-1,int((x+.5)*width/24.)),mini(height-1,int((y+.5)*height/24.)))
            if sample.a==0: continue
            var origin := Vector3(footprint.x+(x+.5)*footprint.z/24.,sample.g,footprint.y+(y+.5)*footprint.w/24.)+direction*.12
            var blocked := false
            for entry in blockers:
                if entry.bounds.intersects_ray(origin,direction)==null: continue
                var triangles: PackedVector3Array = entry.triangles
                for i in range(0,triangles.size(),3):
                    var hit = Geometry3D.ray_intersects_triangle(origin,direction,triangles[i],triangles[i+1],triangles[i+2])
                    if hit != null and origin.distance_to(hit)<80.:
                        blocked = true
                        break
                if blocked: break
            if blocked: visibility.set_pixel(x,y,Color.BLACK)
    visibility.resize(width,height,Image.INTERPOLATE_BILINEAR)
    for y in height:
        for x in width:
            var value := image.get_pixel(x,y)
            value.b = visibility.get_pixel(x,y).r
            image.set_pixel(x,y,value)
    var temporary := path+"."+str(OS.get_process_id())+".tmp"
    var file := FileAccess.open(temporary,FileAccess.WRITE)
    if file:
        file.store_var(image.get_data(),false)
        file.close()
        if DirAccess.rename_absolute(temporary,path)!=OK: DirAccess.remove_absolute(temporary)
    print("STATION_APERTURE cached=false ",roof.get_path())
    return {"map":ImageTexture.create_from_image(image),"footprint":footprint,"top":bounds.end.y}

func _process(_delta: float) -> void:
    if not is_instance_valid(camera) or not is_instance_valid(sun): return
    direction = sun.global_basis.z.normalized()
    var nearest := -1
    var distance := 80.*80.
    if enabled:
        for i in openings.size():
            var bounds: AABB = openings[i].bounds
            var closest := camera.global_position.clamp(bounds.position,bounds.end)
            var d := camera.global_position.distance_squared_to(closest)
            if d<distance:
                distance = d
                nearest = i
    var map_changed := false
    if nearest>=0 and direction.distance_squared_to(openings[nearest].sun_direction)>.0003:
        var refreshed := aperture(openings[nearest].roof)
        openings[nearest].map = refreshed.map
        openings[nearest].sun_direction = direction
        openings[nearest].material.set_shader_parameter("opening_map",refreshed.map)
        map_changed = true
    if active!=nearest or direction.distance_squared_to(last_direction)>.00001 or map_changed:
        active = nearest
        last_direction = direction
        for id in materials.keys():
            var mat: ShaderMaterial = materials[id].get_ref()
            if not mat:
                materials.erase(id)
                continue
            if active>=0: _bind(mat,openings[active])
            else: mat.set_shader_parameter("station_skylight_enabled",false)
    for i in openings.size():
        var entry: Dictionary = openings[i]
        var visible: bool = i==active and ray_quality>0 and sun.light_energy>0 and direction.y>.05
        entry.volume.visible = visible
        if not visible: continue
        entry.material.set_shader_parameter("sun_direction",direction)
        entry.material.set_shader_parameter("sun_colour",sun.light_color)
        entry.material.set_shader_parameter("strength",sun.light_energy*.055)
        entry.material.set_shader_parameter("ray_samples",24 if ray_quality==2 else 16)
