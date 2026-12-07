extends SceneTree

var host
var lab
var out: String
var world: Node3D
var camera: Camera3D
var id: String
var config: Dictionary

func _initialize(): call_deferred("run")

func capture(label: String) -> bool:
    for i in 6:
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image().save_png(out.path_join(label+".png")) == OK

func check_frame() -> bool:
    # Two separate triangles have opposite UV winding, identical positions/normals.
    var arrays := []
    arrays.resize(Mesh.ARRAY_MAX)
    arrays[Mesh.ARRAY_VERTEX] = PackedVector3Array([Vector3.ZERO,Vector3.RIGHT,Vector3.UP,Vector3.ZERO,Vector3.RIGHT,Vector3.UP])
    arrays[Mesh.ARRAY_NORMAL] = PackedVector3Array([Vector3.BACK,Vector3.BACK,Vector3.BACK,Vector3.BACK,Vector3.BACK,Vector3.BACK])
    arrays[Mesh.ARRAY_TEX_UV] = PackedVector2Array([Vector2.ZERO,Vector2.RIGHT,Vector2.DOWN,Vector2.RIGHT,Vector2.ZERO,Vector2.ONE])
    arrays[Mesh.ARRAY_INDEX] = PackedInt32Array([0,1,2,3,4,5])
    var result: Array = lab.with_tangents(arrays)
    var tangents: PackedFloat32Array = result[Mesh.ARRAY_TANGENT]
    var ix: PackedInt32Array = result[Mesh.ARRAY_INDEX]
    return tangents[ix[0]*4+3]*tangents[ix[3]*4+3] < 0.

func test() -> bool:
    var args = OS.get_cmdline_user_args()
    out = args[-1]
    if DirAccess.make_dir_recursive_absolute(out) != OK: return false
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    host.restart_smoke_scene()
    for i in 4: host.competition_test_step(1./60,true)
    world = host.get_node("Presentation")
    lab = world.get_node("MaterialLab")
    var tunnel: bool = "--tunnel" in args
    id = "tracks/dark forest/world/rddrk.bmp" if tunnel else "tracks/badlands/world/valflor.bmp"
    if not lab.surfaces.has(id) or not check_frame(): return false
    if lab.classify("cars/animal/body/16mustang.bmp","window") != "glass" or lab.classify("unlisted.bmp") != "unknown": return false
    config = lab.settings(id)
    if config.source != ("Procedural" if tunnel else "Scanned"): return false
    host.classic_graphics_debug({"enhanced":false,"view":1})
    host.classic_graphics_debug({"enhanced":true,"view":0})
    if lab.selected_material(id).get_shader_parameter("relief_active") != true: return false
    camera = world.get_node("Camera")
    var eye := Vector3(-602,9.35,-880) if tunnel else Vector3(409.32,31.31,320.31)
    var target := Vector3(-626,9.35,-869) if tunnel else Vector3(397.89,26.77,327.10)
    camera.global_position = eye
    camera.look_at(target)
    host.sync_preview_camera_lights()
    var lab_camera := camera.global_transform
    lab.open_lab()
    # The host is externally stepped in this fixture. Refresh ImGui once without
    # advancing simulation, then restore the fixed material-comparison camera.
    if not host.competition_test_step(0.0,false): return false
    camera.global_transform = lab_camera
    await process_frame
    if not lab.panel or not lab.panel.ball.material_override: return false
    if lab.panel is Window or not lab.panel.find_children("*","Control",true,false).is_empty(): return false
    var before: float = lab.panel.light.rotation.y
    await capture("lab-scene")
    if is_equal_approx(before,lab.panel.light.rotation.y): return false
    var preview: Image = lab.panel.ball.get_viewport().get_texture().get_image()
    if preview.save_png(out.path_join("lab-preview.png")) != OK: return false
    lab.panel.close()
    for mode in ["Original","Flat","Procedural","Scanned","Archived","Authored"]:
        if mode in ["Archived","Authored"] and not "--external-fixtures" in args: continue
        host.classic_graphics_debug({"enhanced":mode!="Original","view":1 if mode=="Original" else 0})
        var p := config.duplicate()
        p.source = mode
        if not lab.apply(id,p): return false
        if mode in ["Procedural","Scanned"]:
            var img: Image = lab.selected_material(id).get_shader_parameter("relief_meso").get_image()
            print("MATERIAL_FORMAT ",mode," ",img.get_format()," mips=",img.get_mipmap_count())
            if not img.has_mipmaps() or (OS.has_feature("s3tc") and img.get_format()!=Image.FORMAT_RGTC_RG): return false
        if not await capture(mode): return false
    host.classic_graphics_debug({"enhanced":true,"view":0})
    var sunlight: DirectionalLight3D = world.get_node("Sun")
    for angle in ["grazing","overcast","near","far","drive"]:
        camera.global_position = eye
        camera.look_at(target)
        var energy := sunlight.light_energy
        var rotation := sunlight.rotation_degrees
        if angle=="grazing": sunlight.rotation_degrees.x=-9
        if angle=="overcast": sunlight.light_energy=.06*energy
        if angle=="near":
            camera.global_position = eye-Vector3.UP*.65
            camera.look_at(eye+(target-eye).normalized()*1.8-Vector3.UP*1.5)
        if angle=="far":
            camera.global_position = eye-(target-eye).normalized()*8.0
            camera.look_at(target)
        if angle=="drive":
            for i in 80: host.competition_test_step(.1,true)
            for i in 360: host.drive_test_step(1./60,0,1,0,false)
            host.competition_test_step(0,false)
        host.sync_preview_camera_lights()
        for mode in ["Flat","Procedural"]:
            var p := config.duplicate()
            p.source=mode
            if not lab.apply(id,p) or not await capture(angle+"-"+mode): return false
        sunlight.rotation_degrees = rotation
        sunlight.light_energy = energy
    # Move across the same surveyed road segment for a repeatable temporal check.
    lab.apply(id,config)
    var heading := (target-eye).normalized()
    for i in 32:
        camera.global_position = eye+heading*float(i)*.32
        camera.look_at(camera.global_position+heading*9.-Vector3.UP*.75)
        host.sync_preview_camera_lights()
        await process_frame
        await RenderingServer.frame_post_draw
        if "--motion" in args and root.get_texture().get_image().save_png(out.path_join("motion-%02d.png" % i)) != OK: return false
    if "--save-fixture" in args:
        config.meso=.69
        if not lab.approve(id,config): return false
        host.restart_smoke_scene()
        lab = host.get_node("Presentation/MaterialLab")
        if not is_equal_approx(lab.settings(id).meso,.69): return false
    return true

func run():
    var ok := await test()
    if host:
        root.remove_child(host)
        host.free()
        await create_timer(0.2).timeout
    if ok: print("MATERIAL_LAB_OK")
    else: push_error("Material Lab acceptance failed")
    quit(0 if ok else 1)
