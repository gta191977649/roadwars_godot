extends SceneTree

# Fixed surface views, in renderer coordinates. The stock race grid provides the vehicle view.
const SURFACES = {
    "badlands": [Vector3(409.320004, 31.308769, 320.313317),Vector3(397.885746, 26.772772, 327.102849)],
    "city assault": [Vector3(-171.669755, 3.300002, 87.217704),Vector3(-181.194432, 0.149999, 77.937589)],
    "coliseum": [Vector3(-301.784919, 3.299983, 110.261357),Vector3(-307.811202, 0.149980, 122.115636)],
    "dark forest": [Vector3(-601.771927, 4.898861, -175.953699),Vector3(-588.901439, 1.582540, -172.608471)],
    "frozen valley": [Vector3(111.293429, 2.449746, 1076.324862),Vector3(99.782080, -0.128337, 1069.666870),Vector3(123.384257, 3.063176, 1062.990250),Vector3(111.872909, 0.229433, 1056.332258)],
    "jackknife": [Vector3(-657.351250, 3.300001, 257.257727),Vector3(-652.107960, 0.150001, 245.036929)],
    "mountain run": [Vector3(-130.359934, -0.833791, 170.049209),Vector3(-143.657892, -3.383645, 170.114983)],
    "mystic canyon": [Vector3(-705.880377, 4.100765, 1260.904313),Vector3(-692.614833, 0.469633, 1261.834547)],
    "rwa speedway": [Vector3(-316.380242, -2.722162, 205.844885),Vector3(-311.800667, -5.086677, 218.329575)],
    "sidewinder": [Vector3(-215.196375, 3.027218, -0.940659),Vector3(-205.398435, -1.019031, 8.050468)],
    "underground": [Vector3(276.783398, 2.210734, 210.194636),Vector3(289.749076, -0.779778, 207.239774)],
    "venom beach": [Vector3(-399.100210, 3.328854, 59.482586),Vector3(-407.829952, 0.178854, 69.514116)],
}

func _initialize() -> void:
    call_deferred("run")

func capture(camera: Camera3D, out: String, label: String) -> bool:
    for i in 20:
        await process_frame
        await RenderingServer.frame_post_draw
    print("POSE ", label, " ", camera.global_transform)
    return root.get_texture().get_image().save_png(out.path_join(label + ".png")) == OK

# Secondary views target real upward-facing triangles, using the nearest one
# to the surveyed road camera so a renamed or absent material fails the check.
const SECONDARY = {
    "badlands": "woodroad", "city assault": "cobblestone", "coliseum": "mettunflr",
    "dark forest": "rddrk", "frozen valley": "icrdbrdg", "jackknife": "ground",
    "mountain run": "gravel", "mystic canyon": "sand", "rwa speedway": "grass",
    "sidewinder": "dsand", "underground": "statflr", "venom beach": "sand"
}

func surface_target(world: Node3D, refs: Dictionary, origin: Vector3) -> Vector3:
    var best := Vector3.INF
    var best_distance := INF
    for node in world.find_children("*", "MeshInstance3D", true, false):
        var mesh: Mesh = node.mesh
        if not mesh: continue
        for i in mesh.get_surface_count():
            var mat: Material = node.get_active_material(i)
            if not mat or not refs.has(mat.get_instance_id()): continue
            var points := mesh.surface_get_arrays(i)
            var vertices: PackedVector3Array = points[Mesh.ARRAY_VERTEX]
            var indices: PackedInt32Array = points[Mesh.ARRAY_INDEX]
            for j in range(0,indices.size(),3):
                var a: Vector3 = node.global_transform * vertices[indices[j]]
                var b: Vector3 = node.global_transform * vertices[indices[j+1]]
                var c: Vector3 = node.global_transform * vertices[indices[j+2]]
                if absf((b-a).cross(c-a).normalized().y) < .75: continue
                var center := (a+b+c)/3.
                var dist := origin.distance_squared_to(center)
                if dist < best_distance:
                    best = center
                    best_distance = dist
    return best

func normal_views(world: Node3D, camera: Camera3D, track: String, out: String, host) -> bool:
    var lab = world.get_node("MaterialLab")
    var profiles := {}
    for id in lab.surfaces:
        if not id.begins_with("tracks/"+track+"/world/"): return false
        var mat: ShaderMaterial = lab.selected_material(id)
        if not mat: continue
        var profile: Dictionary = lab.settings(id)
        if mat.get_shader_parameter("relief_active") != true: return false
        for param in ["relief_meso","relief_micro"]:
            var tex: Texture2D = mat.get_shader_parameter(param)
            if not tex or not tex.get_image().has_mipmaps(): return false
        profiles[id] = profile
    for expected in lab.manifest.get_section_keys("materials"):
        if expected.begins_with("tracks/"+track+"/") and not profiles.has(expected):
            push_error("Missing production surface: "+expected)
            return false
    print("NORMAL_BINDINGS ",track," ",profiles.keys())
    var id := "tracks/%s/world/%s.bmp" % [track,SECONDARY[track]]
    if not profiles.has(id): return false
    var positions: Array = SURFACES[track].duplicate()
    var target := surface_target(world,lab.surfaces[id],positions[0])
    if not target.is_finite(): return false
    positions.append(target+Vector3(1.5,1.4,2.5))
    positions.append(target)
    for flat in [true,false]:
        for key in profiles:
            var setting: Dictionary = profiles[key].duplicate()
            if flat: setting.source = "Flat"
            if not lab.apply(key,setting): return false
        for i in range(0,positions.size(),2):
            camera.global_position = positions[i]
            camera.look_at(positions[i+1])
            host.sync_preview_camera_lights()
            if not await capture(camera,out,("flat" if flat else "relief")+"-"+str(i/2)): return false
    camera.global_position = positions[0]
    camera.look_at(positions[1])
    var start := camera.global_transform
    for frame in 12:
        camera.global_transform = start.translated(-start.basis.z*frame*.23)
        host.sync_preview_camera_lights()
        await process_frame
        await RenderingServer.frame_post_draw
        if root.get_texture().get_image().save_png(out.path_join("drive-%02d.png"%frame)) != OK: return false
    return true

func run() -> void:
    root.unfocusable = true
    var args := OS.get_cmdline_user_args()
    var out := args[-1]
    if not out.is_absolute_path() or DirAccess.make_dir_recursive_absolute(out) != OK:
        push_error("An absolute capture directory is required")
        quit(1)
        return
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline": 1, "preset": 1}, false)
    host.restart_smoke_scene()
    for i in 2:
        if not host.competition_test_step(1.0/60.0, true):
            quit(1)
            return
    var world: Node3D = host.get_node("Presentation")
    var camera: Camera3D = world.get_node("Camera")
    var track: String = host.classic_graphics_debug({}).track
    var ok := SURFACES.has(track)
    if ok and not "--ground-baseline" in args:
        var found_course := false
        for mesh in world.find_children("*", "MeshInstance3D", true, false):
            if not mesh.mesh or mesh.mesh.get_surface_count() == 0: continue
            var mat = mesh.get_active_material(0)
            if not mat is ShaderMaterial or not "vec3 course_distance" in mat.shader.code: continue
            var grid: Texture2D = mat.get_shader_parameter("ground_course_cells")
            var lines: Texture2D = mat.get_shader_parameter("ground_course_lines")
            found_course = grid != null and grid.get_width() > 1 and lines != null and lines.get_height() >= 6
            if found_course: break
        ok = found_course
    if ok and "--course-normals" in args:
        ok = await normal_views(world,camera,track,out,host)
    elif ok:
        ok = await capture(camera, out, "grid")
        var poses: Array = SURFACES[track]
        for i in range(0, poses.size(), 2):
            camera.global_position = poses[i]
            camera.look_at(poses[i+1])
            host.sync_preview_camera_lights()
            if not await capture(camera, out, "surface" if i == 0 else "secondary"): ok = false
        if ok and "--ground-motion" in args:
            ok = track == "rwa speedway" and await motion_check(world, camera, out, "--ground-baseline" in args)
    root.remove_child(host)
    host.free()
    if not ok: push_error("Ground course capture failed for " + track)
    quit(0 if ok else 1)

# This open stretch receives direct sunlight. A moving comb pattern appears here
# if a surface compares against its own depth in the filtered sun-shadow map.
func motion_check(world: Node3D, camera: Camera3D, out: String, baseline: bool) -> bool:
    var lights := world.find_children("*", "DirectionalLight3D", true, false)
    if lights.is_empty(): return false
    var sun: DirectionalLight3D = lights[0]
    if not sun.shadow_enabled: return false
    var start := camera.global_transform
    var lit: Array[Image] = []
    var peak := 0.0
    for reference in [false, true]:
        sun.shadow_enabled = not reference
        for frame in 16:
            camera.global_transform = start.translated(-start.basis.z * frame * .13)
            await process_frame
            await RenderingServer.frame_post_draw
            var image := root.get_texture().get_image()
            if not reference:
                lit.append(image)
                if image.save_png(out.path_join("motion-%02d.png" % frame)) != OK: return false
                continue
            # Compare neighboring pixels of the shadow contribution. This cancels
            # the albedo and the legitimate changes in perspective between frames.
            var total := 0.0
            var count := 0
            for y in range(image.get_height()*55/100, image.get_height()*70/100, 2):
                for x in range(image.get_width()*26/100, image.get_width()*47/100, 2):
                    var a := lit[frame].get_pixel(x,y).get_luminance() - image.get_pixel(x,y).get_luminance()
                    var b := lit[frame].get_pixel(x+1,y).get_luminance() - image.get_pixel(x+1,y).get_luminance()
                    total += absf(a-b)
                    count += 1
            peak = maxf(peak, total*255.0/count)
    sun.shadow_enabled = true
    camera.global_transform = start
    print("GROUND_MOTION peak shadow ripple in 8-bit levels = ", peak)
    return baseline or peak < 1.2
