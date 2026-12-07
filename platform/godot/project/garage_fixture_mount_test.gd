extends SceneTree

var host: Node
var output := ""
var total := 0

func _initialize() -> void:
    call_deferred("run")

func check_mounts(label: String) -> bool:
    var rig := host.find_child("InteriorLighting",true,false)
    if not rig: return false
    for fixture in rig.fixtures:
        if not fixture.has_meta("mount_surface"): return false
        var surface := get_root().get_node(fixture.get_meta("mount_surface")) as MeshInstance3D
        var point: Vector3 = fixture.get_meta("mount_contact")
        var normal: Vector3 = fixture.get_meta("mount_normal")
        var found := false
        # Independently intersect the mounting surface with a short segment
        # through the backplate, using the engine's triangle intersection.
        for index in surface.mesh.get_surface_count():
            var arrays := surface.mesh.surface_get_arrays(index)
            var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
            var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX] if arrays[Mesh.ARRAY_INDEX] != null else PackedInt32Array(range(vertices.size()))
            for i in range(0,indices.size(),3):
                var hit = Geometry3D.segment_intersects_triangle(point-normal*.02,point+normal*.02,
                    surface.to_global(vertices[indices[i]]),surface.to_global(vertices[indices[i+1]]),surface.to_global(vertices[indices[i+2]]))
                if hit != null and point.distance_to(hit)<.001: found = true
        if not found: return false
        var plate: MeshInstance3D = fixture.get_node("MountPlate")
        var arm: MeshInstance3D = fixture.get_node("MountArm")
        if float(arm.mesh.height)>.34: return false
        if plate.global_position.distance_to(point+normal*.005)>.001: return false
        var half: Vector3 = arm.global_basis.y*float(arm.mesh.height)*.5
        var ends := [arm.global_position-half,arm.global_position+half]
        var rear: Vector3 = fixture.to_global(Vector3(0,0,.11))
        if minf(ends[0].distance_to(rear),ends[1].distance_to(rear))>.009: return false
        if minf(ends[0].distance_to(point+normal*.015),ends[1].distance_to(point+normal*.015))>.009: return false
        total += 1
    print("FIXTURE_MOUNTS ",label," count=",rig.fixtures.size())
    return not rig.fixtures.is_empty()

func verify() -> bool:
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    for index in 12:
        if not host.preview_frontend_screen("select_character",1.0,""): return false
        if index >= 6 and not host.frontend_test_step(.31,"down"): return false
        for step in index%6:
            if not host.frontend_test_step(0,"") or not host.frontend_test_step(.31,"right"): return false
        if not host.frontend_test_step(0,"") or not host.frontend_test_step(.31,"accept"): return false
        if not host.preview_frontend_screen("modify_vehicle",3.0,""): return false
        if not check_mounts("character-%02d"%index): return false
        if not output.is_empty():
            for i in 5:
                await process_frame
                await RenderingServer.frame_post_draw
            root.get_texture().get_image().save_png(output.path_join("character-%02d.png"%index))
    for page in ["tires","drive_train","weapons","armor","repair","paint"]:
        if not host.preview_frontend_screen("modify_vehicle",3.0,page) or not check_mounts(page): return false
    return true

func run() -> void:
    root.unfocusable = true
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-output="): output = arg.trim_prefix("--capture-output=")
    if not output.is_empty(): DirAccess.make_dir_recursive_absolute(output)
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    var ok := await verify()
    root.remove_child(host)
    ok = ok and host.get_live_rids() == 0
    host.free()
    await process_frame
    print("ROADWARS_FIXTURE_MOUNTS_OK ",total if ok else -1)
    quit(0 if ok else 1)
