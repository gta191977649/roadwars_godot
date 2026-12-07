extends SceneTree

func _initialize() -> void: call_deferred("run")

func capture(out: String, label: String) -> Image:
    for i in 20:
        await process_frame
        await RenderingServer.frame_post_draw
    var image := root.get_texture().get_image()
    image.save_png(out.path_join(label+".png"))
    return image

func difference(a: Image, b: Image) -> float:
    var sum := 0.
    var count := 0
    for y in range(a.get_height()/3,a.get_height(),3):
        for x in range(a.get_width()/4,a.get_width()*3/4,3):
            sum += absf(a.get_pixel(x,y).get_luminance()-b.get_pixel(x,y).get_luminance())
            count += 1
    return sum/count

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
    var weather: Node3D = world.get_node("WeatherLights")
    var lamps := get_nodes_in_group("underground_train_headlamps")
    var ok := lamps.size() == 8
    var selected: MeshInstance3D
    for lamp in lamps:
        if lamp.global_position.x < 1000:
            selected = lamp
            break
    if not selected:
        push_error("Missing active train cab lamps")
        quit(1)
        return
    var p := selected.global_position
    var forward := -selected.global_basis.z
    camera.global_position = p+forward*13.+Vector3.UP*.9
    camera.look_at(p+Vector3.DOWN*.3)
    host.sync_preview_camera_lights()
    var lit := await capture(out,"train-lit")
    var coronas := 0
    for lamp in lamps:
        for child in lamp.get_children():
            if child is MeshInstance3D and child.visible: coronas += 1
    ok = coronas >= 2 and ok
    weather.options["Headlight projection"] = false
    var plain := await capture(out,"train-no-projection")
    var projected := difference(lit,plain)
    weather.options["Enhanced coronas"] = false
    var bare := await capture(out,"train-no-corona")
    var halo := difference(plain,bare)
    print("TRAIN_RESPONSE projection=",projected," halo=",halo," lamps=",lamps.size()," visible_coronas=",coronas)
    ok = projected > .0001 and halo > .00001 and ok
    var old := selected.global_position
    host.competition_test_step(.5,true)
    ok = selected.global_position.distance_to(old) > .5 and ok
    for i in 3:
        host.restart_smoke_scene()
        host.competition_test_step(.1,true)
        ok = get_nodes_in_group("underground_train_headlamps").size() == 8 and ok
    root.remove_child(host)
    host.free()
    ok = get_nodes_in_group("underground_train_headlamps").is_empty() and ok
    if not ok: push_error("Train lighting regression failed")
    else: print("TRAIN_LIGHTING_OK")
    quit(0 if ok else 1)
