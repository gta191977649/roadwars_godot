extends SceneTree

var host
var out: String

func _initialize() -> void:
    call_deferred("run")

func capture(label: String) -> bool:
    for i in 8:
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image().save_png(out.path_join(label + ".png")) == OK

func measure(label: String) -> void:
    var times := PackedFloat32Array()
    for i in 150:
        await process_frame
        await RenderingServer.frame_post_draw
        if i >= 50:
            times.append(RenderingServer.viewport_get_measured_render_time_gpu(root.get_viewport_rid()))
    times.sort()
    print("INTERIOR_GPU ", label, " median = ", times[50], " p95 = ", times[94])

# Move the intact player visual along a surveyed level stretch for reproducible shadow captures.
# Physics stays paused and wheel/chassis transforms remain exactly as presented by the race.
func capture_vehicle_pass(world: Node3D, camera: Camera3D) -> bool:
    var car := world.get_node("Animal") as Node3D
    var old_camera := camera.global_transform
    var old_car := car.transform
    var centers: Array[Vector3] = []
    var floor_y := INF
    for wheel in ["Tire1", "Tire2", "Tire3", "Tire4"]:
        var found := false
        for mesh in car.get_node(wheel).find_children("*", "MeshInstance3D", true, false):
            if not mesh.is_visible_in_tree():
                continue
            var bounds: AABB = mesh.global_transform * mesh.get_aabb()
            floor_y = minf(floor_y, bounds.position.y)
            if not found:
                centers.append(bounds.get_center())
                found = true
        if not found:
            return false
    var pivot := (centers[0] + centers[1] + centers[2] + centers[3]) / 4.0
    pivot.y = floor_y
    # RacePresentation submits the active damage LOD at the original body mesh pose.
    var body: Node3D = car.find_child("1024Body", true, false)
    if not body:
        return false
    var body_parts := body.find_children("*", "MeshInstance3D", false, false)
    if body_parts.is_empty():
        return false
    var body_pose: Transform3D = body_parts[0].global_transform
    var damage_parts: Array[MeshInstance3D] = []
    for candidate in world.get_children():
        if candidate is MeshInstance3D and candidate.is_visible_in_tree():
            if candidate.global_transform.is_equal_approx(body_pose):
                damage_parts.append(candidate)
    if damage_parts.is_empty():
        return false
    var heading := centers[0] + centers[1] - centers[2] - centers[3]
    heading.y = 0
    for i in 40:
        var t := i / 39.0
        var start := Vector3(-609, 7.73, -877)
        var bend := Vector3(-622, 7.73, -869.5)
        var finish := Vector3(-638, 7.73, -865)
        var a := start.lerp(bend, t)
        var b := bend.lerp(finish, t)
        var pos := a.lerp(b, t)
        var forward := (b - a).normalized()
        var orientation := Basis(Vector3.UP, heading.normalized().signed_angle_to(forward, Vector3.UP))
        car.transform = Transform3D(orientation, pos - orientation * pivot)
        for part in damage_parts:
            part.global_transform = car.transform * body_pose
        camera.global_position = pos - forward * 6.2 + Vector3.UP * 2.0
        camera.look_at(pos + forward * 4.5 + Vector3.UP * 0.9)
        if host.has_method("sync_preview_camera_lights"):
            host.sync_preview_camera_lights()
        if i == 20 and "--ground" in OS.get_cmdline_user_args():
            if not await check_ground(world, pos):
                return false
        if not await capture("vehicle-%03d" % i):
            return false
    car.transform = old_car
    for part in damage_parts:
        part.global_transform = body_pose
    camera.global_transform = old_camera
    if host.has_method("sync_preview_camera_lights"):
        host.sync_preview_camera_lights()
    return true

func check_ground(world: Node3D, car_position: Vector3) -> bool:
    var road: ShaderMaterial
    for mesh in world.find_children("*", "MeshInstance3D", true, false):
        if not mesh.mesh or not mesh.mesh.get_surface_count(): continue
        var mat = mesh.mesh.surface_get_material(0)
        if mat is ShaderMaterial and "float path_offset" in mat.shader.code:
            road = mat
            break
    if not road: return false
    var art: Texture2D = road.get_shader_parameter("ground_layers")
    if not art or not art.get_image().has_mipmaps(): return false
    var contacts: Image = road.get_shader_parameter("tire_contacts").get_image()
    var tires := 0
    for i in contacts.get_width():
        var p := contacts.get_pixel(i, 0)
        if p.a > 0 and Vector3(p.r,p.g,p.b).distance_to(car_position) < 4:
            tires += 1
    if tires < 4:
        push_error("Missing road contacts under the vehicle: %d" % tires)
        return false
    var settings: Dictionary = host.classic_graphics_debug({})
    var plain := {"ground_detail":0, "ground_macro":0, "ground_wear":0, "ground_contact":0,
        "ground_rough_min":.74, "ground_rough_max":.74}
    var restore := {}
    for key in plain: restore[key] = settings[key]
    host.classic_graphics_debug(plain)
    if not await capture("ground-base"): return false
    var base := root.get_texture().get_image()
    host.classic_graphics_debug(restore)
    if not await capture("ground-art"): return false
    var layered := root.get_texture().get_image()
    var sum := 0.0
    var count := 0
    for y in range(base.get_height()*2/3, base.get_height(), 4):
        for x in range(0, base.get_width()/3, 4):
            sum += absf(layered.get_pixel(x,y).get_luminance()-base.get_pixel(x,y).get_luminance())
            count += 1
    print("GROUND_ART tires=",tires," mean_pixel_delta=",sum/count)
    return sum/count > .001

func check_lamp_range(world: Node3D, camera: Camera3D, draw_distance: float) -> bool:
    var pose := camera.global_transform
    var rig: Node3D = world.get_node("InteriorLighting")
    var anchor := Vector3.ZERO
    var nearest := INF
    for light in rig.get_children():
        if light is SpotLight3D and light.visible:
            var distance := pose.origin.distance_squared_to(light.global_position)
            if distance < nearest:
                nearest = distance
                anchor = light.global_position
    if nearest == INF: return false
    var energies: Array[float] = []
    for height in [draw_distance-20.0, draw_distance-5.0, draw_distance-.25, draw_distance+1.0]:
        camera.global_position = anchor + Vector3.UP*height
        host.sync_preview_camera_lights()
        var energy := 0.0
        for light in rig.get_children():
            if light is SpotLight3D and light.visible and light.global_position.is_equal_approx(anchor):
                energy = light.light_energy
        energies.append(energy)
    camera.global_transform = pose
    host.sync_preview_camera_lights()
    print("TUNNEL_RANGE samples=",energies)
    return energies[0] > 0 and energies[1] > 0 and energies[0] >= energies[1] and energies[1] > energies[2] and energies[3] == 0

func response(a: Image, b: Image, region: Rect2) -> float:
    var delta := 0.0
    var count := 0
    for y in range(int(region.position.y*a.get_height()),int(region.end.y*a.get_height()),2):
        for x in range(int(region.position.x*a.get_width()),int(region.end.x*a.get_width()),2):
            delta += absf(a.get_pixel(x,y).get_luminance()-b.get_pixel(x,y).get_luminance())
            count += 1
    return delta/maxi(count,1)

func check_skylight(enhanced: bool) -> bool:
    var sky: Node = host.find_child("ULSky",true,false)
    if not sky: return false
    var sky_meshes := sky.find_children("*","MeshInstance3D",true,false)
    if sky_meshes.is_empty(): return false
    var mat: Material = sky_meshes[0].get_active_material(0)
    if mat.next_pass != null: return false
    var environment: Environment = host.find_child("Environment",true,false).environment
    if not enhanced: return not environment.glow_enabled
    if not environment.glow_enabled or not await capture("sky-on"): return false
    var on := root.get_texture().get_image()
    environment.glow_enabled = false
    var ok := await capture("sky-off")
    var off := root.get_texture().get_image()
    environment.glow_enabled = true
    if not ok: return false
    var roof := response(on,off,Rect2(.30,0.,.38,.065))
    var car := response(on,off,Rect2(.36,.44,.32,.15))
    print("SKYLIGHT_BLOOM roof=",roof," vehicle=",car)
    # Shared Environment bloom also admits bright car/lamp highlights, especially
    # in Compatibility. Check halo response without requiring the removed
    # skylight-only pass to leave every other highlight untouched.
    return roof > .0001 and car >= -.0005

func check_sunshaft(rig: Node3D) -> bool:
    var source := rig.get_node_or_null("Skylight/ExteriorSun") as SpotLight3D
    var air := rig.get_node_or_null("Skylight/GodRays") as MeshInstance3D
    if not source or not source.shadow_enabled or not air: return false
    if not await capture("sun-on"): return false
    var on := root.get_texture().get_image()
    air.hide()
    if not await capture("sun-clear"): return false
    var clear := root.get_texture().get_image()
    source.hide()
    if not await capture("sun-off"): return false
    var off := root.get_texture().get_image()
    source.show()
    air.show()
    var beam := response(on,clear,Rect2(.33,.06,.40,.30))
    var floor_light := response(clear,off,Rect2(.23,.66,.54,.07))
    print("SKYLIGHT_SHAFT air=",beam," floor=",floor_light)
    var vehicle_light := response(clear,off,Rect2(.36,.36,.21,.15))
    print("SKYLIGHT_SHAFT vehicle=",vehicle_light)
    return beam > .001 and maxf(floor_light,vehicle_light) > .001

func check_workshop(rig: Node3D) -> bool:
    var lamps: Array = rig.find_children("*", "SpotLight3D", false, false)
    var fixtures: Array = rig.fixtures
    if lamps.size() < 4 or fixtures.is_empty(): return false
    if rig.has_node("WorkshopAir"): return false
    var sheets := {}
    for mesh in rig.get_parent().find_children("*", "MeshInstance3D", true, false):
        if not mesh.is_visible_in_tree() or not mesh.mesh or not mesh.mesh.get_surface_count(): continue
        var mat = mesh.get_active_material(0)
        if mat is ShaderMaterial and "uniform int room_material_kind" in mat.shader.code:
            var tex: Texture2D = mat.get_shader_parameter("diffuse_map")
            if not tex or not tex.get_image().has_mipmaps(): return false
            var kind: int = mat.get_shader_parameter("room_material_kind")
            if kind <= 0: return false
            sheets[kind] = true
    if sheets.size() < 5: return false
    print("WORKSHOP_LIVE lights=",lamps.size()," fixtures=",fixtures.size()," sheets=",sheets.keys())
    for lamp in fixtures:
        if not lamp.shadow_enabled: return false
    if not await capture("live-on"): return false
    var lit := root.get_texture().get_image()
    for lamp in lamps: lamp.hide()
    if not await capture("live-off"): return false
    var unlit := root.get_texture().get_image()
    for lamp in lamps: lamp.show()
    for lamp in rig.stand_lights: lamp.hide()
    if not await capture("stand-off"): return false
    var stand_off := root.get_texture().get_image()
    for lamp in rig.stand_lights: lamp.show()
    for lamp in fixtures: lamp.get_node("ScatteredLight").hide()
    if not await capture("air-off"): return false
    var clear := root.get_texture().get_image()
    var light_delta := 0.0
    var air_delta := 0.0
    var samples := 0
    for y in range(lit.get_height()/5,lit.get_height()*7/10,4):
        for x in range(lit.get_width()/3,lit.get_width()*9/10,4):
            var value := lit.get_pixel(x,y).get_luminance()
            light_delta += absf(value-unlit.get_pixel(x,y).get_luminance())
            air_delta += absf(value-clear.get_pixel(x,y).get_luminance())
            samples += 1
    var vehicle := response(lit,stand_off,Rect2(.36,.44,.32,.15))
    var wall := response(lit,stand_off,Rect2(.78,.19,.15,.14))
    # The view includes the back-wall fixture. Exclude the car and moving UI
    # when measuring its small, localized contribution.
    var around_lens := response(lit,clear,Rect2(.34,.19,.05,.095))
    var away_from_lens := response(lit,clear,Rect2(.78,.19,.15,.14))
    print("WORKSHOP_RESPONSE lights=",light_delta/samples," air=",air_delta/samples,
        " vehicle_key=",vehicle," wall_spill=",wall," lens_air=",around_lens,
        " wall_air=",away_from_lens)
    if light_delta/samples < .012 or vehicle < .04 or vehicle < wall*2.: return false
    if around_lens < .001 or away_from_lens > .003: return false
    for lamp in fixtures: lamp.get_node("ScatteredLight").show()
    return true

func test() -> bool:
    var args := OS.get_cmdline_user_args()
    if args.is_empty():
        return false
    out = args[-1]
    if not out.is_absolute_path() or DirAccess.make_dir_recursive_absolute(out) != OK:
        return false
    var quality := 2 if "--cinematic" in args else 1
    if "--low" in args: quality = 0
    var style := 0 if "--original" in args else 1
    var expect_bake := "--before" not in args and style == 1
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    if not host.graphics_test_apply({"pipeline": style, "preset": quality}, false):
        return false
    RenderingServer.viewport_set_measure_render_time(root.get_viewport_rid(), true)
    if "--race" in args:
        host.restart_smoke_scene()
        for i in 8:
            if not host.competition_test_step(.1, true):
                return false
        var world: Node3D = host.get_node("Presentation")
        var camera: Camera3D = world.get_node("Camera")
        var eye := Vector3(-602, 9.35, -880)
        if "--dark-forest" in args:
            camera.global_position = eye
            camera.look_at(Vector3(-626, 9.35, -869))
            if host.has_method("sync_preview_camera_lights"):
                host.sync_preview_camera_lights()
            if expect_bake != world.has_node("InteriorLighting"):
                return false
            if "--range" in args and not check_lamp_range(world, camera, 116.0 if quality == 2 else 84.0):
                return false
            if not await capture("tunnel"):
                return false
            if "--timing" in args:
                await measure("tunnel")
            if "--vehicle-pass" in args:
                if not await capture_vehicle_pass(world, camera):
                    return false
            if "--clip" in args:
                for i in 40:
                    camera.global_position = eye.lerp(Vector3(-629, 9.35, -868), i / 39.0)
                    camera.look_at(Vector3(-650, 9.35, -861))
                    if host.has_method("sync_preview_camera_lights"):
                        host.sync_preview_camera_lights()
                    if not await capture("drive-%03d" % i):
                        return false
        else:
            if not await capture("track"):
                return false
    else:
        if "--characters" in args:
            for index in 12:
                if not host.preview_frontend_screen("select_character", 1.0, ""):
                    return false
                if index >= 6 and not host.frontend_test_step(.31, "down"):
                    return false
                for step in index % 6:
                    if not host.frontend_test_step(0, "") or not host.frontend_test_step(.31, "right"):
                        return false
                if not host.frontend_test_step(0, "") or not host.frontend_test_step(.31, "accept"):
                    return false
                if not host.preview_frontend_screen("modify_vehicle", 3.0, ""):
                    return false
                if not await capture("character-%02d" % index):
                    return false
        for page in ["", "tires", "drive_train", "weapons", "armor", "repair", "paint"]:
            if not host.preview_frontend_screen("modify_vehicle", 3.0, page):
                return false
            var present = host.find_children("InteriorLighting", "Node3D", true, false)
            if expect_bake != (present.size() == 1):
                return false
            if page == "" and "--sunshaft" in args:
                if style == 1 and not await check_sunshaft(present[0]): return false
                if style == 0 and host.find_child("SunShaft",true,false): return false
            if page == "" and "--skylight" in args and not await check_skylight(style == 1 and quality > 0):
                return false
            if page == "" and expect_bake and "--workshop" in args:
                if not await check_workshop(present[0]):
                    return false
            var label: String = "garage" if page == "" else page
            if not await capture(label):
                return false
            if page == "" and "--timing" in args:
                await measure(label)
            if page == "" and "--clip" in args:
                for i in 32:
                    if not host.frontend_test_step(.08, ""):
                        return false
                    if not await capture("rotate-%03d" % i):
                        return false
        if not host.preview_frontend_screen("main_menu", 1.0, ""):
            return false
        if not host.find_children("InteriorLighting", "Node3D", true, false).is_empty():
            return false
    return true

func run() -> void:
    var success := await test()
    if host:
        root.remove_child(host)
        host.free()
    if success:
        print("INTERIOR_TEST_OK")
    else:
        push_error("Interior scene or capture check failed")
    quit(0 if success else 1)
