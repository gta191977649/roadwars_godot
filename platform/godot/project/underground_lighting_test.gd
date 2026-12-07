extends SceneTree

# Surveyed stock station road views, in renderer coordinates.
const VIEWS := [
    [Vector3(552, -10, -150), Vector3(540, -11, -225)],
    [Vector3(537, -10, -350), Vector3(537, -11, -420)],
    [Vector3(553, -10, -590), Vector3(570, -11, -660)],
    [Vector3(615, -10, 90), Vector3(601, -11, 25)],
]

func _initialize() -> void:
    call_deferred("run")

func capture(out: String, label: String) -> float:
    for i in 12:
        await process_frame
        await RenderingServer.frame_post_draw
    var image := root.get_texture().get_image()
    if image.save_png(out.path_join(label + ".png")) != OK: return -1
    var sum := 0.0
    var readable := 0
    var count := 0
    var warm := Vector3.ZERO
    var clipped := 0
    for y in range(image.get_height()*3/5, image.get_height()*9/10, 3):
        for x in range(image.get_width()*2/5, image.get_width()*3/5, 3):
            var value := image.get_pixel(x,y).get_luminance()
            var colour := image.get_pixel(x,y)
            warm += Vector3(colour.r,colour.g,colour.b)
            sum += value
            clipped += int(value > .85)
            readable += int(value > .035)
            count += 1
    print("UNDERGROUND_PIXELS ",label," mean=",sum/count," readable=",float(readable)/count)
    if label != "vehicle" and "--expect-improved" in OS.get_cmdline_user_args() and warm.x < warm.z*1.1:
        return -1
    if label != "vehicle" and "--expect-improved" in OS.get_cmdline_user_args() and float(clipped)/count > .15:
        return -1
    return float(readable)/count

func place_vehicle(world: Node3D) -> bool:
    var car := world.get_node("Animal") as Node3D
    var pivot := Vector3.ZERO
    var floor_y := INF
    for wheel in ["Tire1","Tire2","Tire3","Tire4"]:
        var parts := car.get_node(wheel).find_children("*","MeshInstance3D",true,false)
        if parts.is_empty(): return false
        var bounds: AABB = parts[0].global_transform * parts[0].get_aabb()
        pivot += bounds.get_center() / 4.
        floor_y = minf(floor_y,bounds.position.y)
    pivot.y = floor_y
    var body := car.find_child("1024Body",true,false)
    if not body: return false
    var parts := body.find_children("*","MeshInstance3D",false,false)
    if parts.is_empty(): return false
    var body_pose: Transform3D = parts[0].global_transform
    var delta := Vector3(549,-12.89,-164)-pivot
    for part in world.get_children():
        if part is MeshInstance3D and part.global_transform.is_equal_approx(body_pose):
            part.position += delta
    car.position += delta
    return true

func check_vehicle_exposure(world: Node3D, camera: Camera3D) -> bool:
    var image := root.get_texture().get_image()
    var min_uv := Vector2(INF,INF)
    var max_uv := Vector2(-INF,-INF)
    for mesh in world.get_node("Animal").find_children("*","MeshInstance3D",true,false):
        if not mesh.is_visible_in_tree(): continue
        var bounds: AABB = mesh.global_transform*mesh.get_aabb()
        for corner in 8:
            var uv := camera.unproject_position(bounds.get_endpoint(corner))
            min_uv = min_uv.min(uv)
            max_uv = max_uv.max(uv)
    var count := 0
    var clipped := 0
    for y in range(maxi(0,int(min_uv.y)),mini(image.get_height(),int(max_uv.y)),2):
        for x in range(maxi(0,int(min_uv.x)),mini(image.get_width(),int(max_uv.x)),2):
            clipped += int(image.get_pixel(x,y).get_luminance() > .85)
            count += 1
    var fraction := float(clipped)/maxi(1,count)
    print("UNDERGROUND_VEHICLE clipped_fraction=",fraction)
    return count > 0 and fraction < .15

func run() -> void:
    var args := OS.get_cmdline_user_args()
    var out := args[-1]
    if not out.is_absolute_path() or DirAccess.make_dir_recursive_absolute(out) != OK:
        quit(1)
        return
    var enhanced := not "--original" in args
    var quality := 2 if "--cinematic" in args else 1
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    var ok: bool = host.graphics_test_apply({"pipeline":int(enhanced),"preset":quality},false)
    host.restart_smoke_scene()
    ok = host.competition_test_step(.1,true) and ok
    var world: Node3D = host.get_node("Presentation")
    var camera: Camera3D = world.get_node("Camera")
    var rig := world.get_node_or_null("InteriorLighting")
    ok = ok and (enhanced == (rig != null))
    if enhanced and "--expect-improved" in args:
        ok = ok and rig.find_children("*","MeshInstance3D",false,false).is_empty()
        var lights := 0
        for child in rig.get_children():
            if child is Light3D: lights += 1
        ok = ok and lights == (3 if quality == 2 else 2)
        var lab := world.get_node("MaterialLab")
        for texture in ["statflr","statwldoor","subwayceil"]:
            var id := "tracks/underground/world/%s.bmp" % texture
            var mat: ShaderMaterial = lab.selected_material(id)
            ok = ok and mat != null and mat.get_shader_parameter("relief_active") == true
            if mat:
                var finish: Vector4 = mat.get_shader_parameter("relief_finish")
                ok = ok and finish.x >= .7 and finish.y < .2
    for i in VIEWS.size():
        camera.global_position = VIEWS[i][0]
        camera.look_at(VIEWS[i][1])
        host.sync_preview_camera_lights()
        var readable := await capture(out,"live-%d" % i)
        if "--expect-improved" in args and enhanced:
            # Preserve the dark original artwork instead of requiring a uniformly
            # lit floor. Most of the sampled lane must still remain readable.
            ok = readable > .55 and ok
        if enhanced and rig:
            for light in rig.get_children():
                if light is Light3D: light.hide()
            # Keep cached direct illumination when the live shadow pool is absent.
            for mesh in world.find_children("*","MeshInstance3D",true,false):
                if not mesh.mesh: continue
                var mat := mesh.get_active_material(0) as ShaderMaterial
                if not mat or mat.get_shader_parameter("interior_lit") != true: continue
                var state: ImageTexture = mat.get_shader_parameter("interior_live")
                var image := state.get_image()
                image.fill(Color.BLACK)
                state.update(image)
                break
            readable = await capture(out,"baked-%d" % i)
            if "--expect-improved" in args: ok = readable > .55 and ok
        # Force the light selector to refresh after manually testing its fallback.
        camera.global_position += Vector3(200,0,0)
        host.sync_preview_camera_lights()
    if enhanced:
        ok = place_vehicle(world) and ok
        camera.global_position = VIEWS[0][0]
        camera.look_at(VIEWS[0][1])
        host.sync_preview_camera_lights()
        ok = await capture(out,"vehicle") >= 0 and ok
        if "--expect-improved" in args:
            ok = check_vehicle_exposure(world,camera) and ok
    root.remove_child(host)
    host.free()
    if not ok: push_error("Underground lighting regression failed")
    else: print("UNDERGROUND_LIGHTING_OK")
    quit(0 if ok else 1)
