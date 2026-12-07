extends SceneTree

func _initialize() -> void: call_deferred("run")

func tunnel_priority(id: String) -> int:
    var tile := id.get_file()
    for stem in ["tun","minefl","cavfl","cavrd","statfl","rddrk"]:
        if stem in tile: return 0
    return 1

# Independently read the original glow cards, rather than trusting generated light data.
func authored_anchors(world: Node3D) -> Array[Vector3]:
    var anchors: Array[Vector3] = []
    for mesh in world.find_children("*","MeshInstance3D",true,false):
        if not mesh.mesh: continue
        var mat := mesh.get_active_material(0) as ShaderMaterial
        if not mat or not "tunnel_halo_position" in mat.shader.code: continue
        var arrays: Array = mesh.mesh.surface_get_arrays(0)
        var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
        var uv: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
        var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
        for i in range(0,indices.size(),3):
            var a := indices[i]
            var b := indices[i+1]
            var c := indices[i+2]
            var u := uv[b]-uv[a]
            var v := uv[c]-uv[a]
            var q := Vector2(.5,.5)-uv[a]
            var det := u.cross(v)
            if absf(det) < .0001: continue
            var x := q.cross(v)/det
            var y := u.cross(q)/det
            if x < -.001 or y < -.001 or x+y > 1.001: continue
            anchors.append(mesh.global_transform*(vertices[a]+(vertices[b]-vertices[a])*x+(vertices[c]-vertices[a])*y))
    return anchors

func check_alignment(world: Node3D, anchors: Array[Vector3]) -> bool:
    var rig := world.get_node_or_null("InteriorLighting")
    if not rig: return true
    if not rig.find_children("*","MeshInstance3D",false,false).is_empty(): return false
    for light in rig.get_children():
        if not light is SpotLight3D or not light.visible: continue
        var distance := INF
        for p in anchors: distance = minf(distance,p.distance_to(light.global_position))
        print("FIXTURE_ALIGNMENT ",light.global_position," anchor_error=",distance)
        if not anchors.is_empty() and distance > .05: return false
    return true

func run() -> void:
    var args := OS.get_cmdline_user_args()
    var out := args[-1]
    DirAccess.make_dir_recursive_absolute(out)
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    host.restart_smoke_scene()
    host.competition_test_step(.1,true)
    var world: Node3D = host.get_node("Presentation")
    var camera: Camera3D = world.get_node("Camera")
    var lab: Node3D = world.get_node("MaterialLab")
    var candidates: Array = []
    var anchors := authored_anchors(world)
    var aligned := true
    var ids: Array = lab.surfaces.keys()
    ids.sort_custom(func(a,b): return tunnel_priority(a)<tunnel_priority(b))
    for id in ids:
        if not id.begins_with("tracks/"): continue
        if lab.settings(id).kind in ["grass","unknown"]: continue
        var tile: String = id.get_file()
        if "wall" in tile or "ceil" in tile or "tuncel" in tile or "tunwal" in tile or "statwl" in tile: continue
        if tile in ["cavern.bmp","mettun1.bmp","mettun2.bmp"]: continue
        for mesh in world.find_children("*","MeshInstance3D",true,false):
            if not mesh.mesh: continue
            var mat := mesh.get_active_material(0) as ShaderMaterial
            if not mat or not lab.surfaces[id].has(mat.get_instance_id()): continue
            if mat.get_shader_parameter("has_cover") != true: continue
            var cover: Texture2D = mat.get_shader_parameter("cover_map")
            var bounds: Vector4 = mat.get_shader_parameter("cover_bounds")
            var image := cover.get_image()
            var arrays: Array = mesh.mesh.surface_get_arrays(0)
            var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
            var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
            for i in range(0,indices.size(),3):
                var a: Vector3 = mesh.global_transform*vertices[indices[i]]
                var b: Vector3 = mesh.global_transform*vertices[indices[i+1]]
                var c: Vector3 = mesh.global_transform*vertices[indices[i+2]]
                if absf((b-a).cross(c-a).normalized().y) < .65: continue
                var p := (a+b+c)/3.
                var uv := Vector2((p.x-bounds.x)*bounds.z,(p.z-bounds.y)*bounds.w)
                if uv.x < 0 or uv.y < 0 or uv.x >= 1 or uv.y >= 1: continue
                var span := image.get_pixel(int(uv.x*image.get_width()),int(uv.y*image.get_height()))
                if span.b < .75 or p.y < span.r-.5 or p.y > span.g-2.: continue
                var near := false
                for existing in candidates:
                    if existing.point.distance_to(p) < 65.: near = true
                if near: continue
                var direction := b-a if b.distance_squared_to(a)>c.distance_squared_to(a) else c-a
                direction.y = 0
                candidates.append({"point":p,"direction":direction.normalized(),"material":id})
    var report: Array = []
    for index in mini(candidates.size(),8):
        var entry: Dictionary = candidates[index]
        camera.global_position = entry.point+Vector3.UP*1.8
        camera.look_at(entry.point+entry.direction*18.+Vector3.UP*1.4)
        host.sync_preview_camera_lights()
        if "--verify-fixtures" in args: aligned = check_alignment(world,anchors) and aligned
        for frame in 12:
            await process_frame
            await RenderingServer.frame_post_draw
        var image := root.get_texture().get_image()
        image.save_png(out.path_join("tunnel-%02d.png" % index))
        var sum := 0.
        var count := 0
        var readable := 0
        for y in range(image.get_height()*3/5,image.get_height()*9/10,3):
            for x in range(image.get_width()/4,image.get_width()*3/4,3):
                var value := image.get_pixel(x,y).get_luminance()
                sum += value
                readable += int(value > .035)
                count += 1
        entry["mean"] = sum/count
        entry["readable"] = float(readable)/count
        print("TUNNEL_AUDIT ",index," ",entry)
        report.append(entry)
    var file := FileAccess.open(out.path_join("report.json"),FileAccess.WRITE)
    file.store_string(JSON.stringify(report,"  "))
    root.remove_child(host)
    host.free()
    if not aligned: push_error("Tunnel lights do not match authored fixture anchors")
    else: print("TUNNEL_AUDIT_OK views=",report.size())
    quit(0 if aligned else 1)
