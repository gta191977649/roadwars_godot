extends SceneTree

func _initialize() -> void: call_deferred("run")

func capture(out: String, label: String) -> Image:
    for i in 12:
        await process_frame
        await RenderingServer.frame_post_draw
    var image := root.get_texture().get_image()
    image.save_png(out.path_join(label+".png"))
    return image

func difference(a: Image, b: Image) -> float:
    var total := 0.
    var count := 0
    for y in range(0,a.get_height(),3):
        for x in range(0,a.get_width(),3):
            total += absf(a.get_pixel(x,y).get_luminance()-b.get_pixel(x,y).get_luminance())
            count += 1
    return total/count

func run() -> void:
    var out := OS.get_cmdline_user_args()[-1]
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
    var shafts: MeshInstance3D = world.get_node("TunnelSunShafts")
    camera.global_position = Vector3(-900,-1,265)
    camera.look_at(Vector3(-940,1,265))
    host.sync_preview_camera_lights()
    var lit := await capture(out,"forward-rays")
    shafts.hide()
    var clear := await capture(out,"forward-no-rays")
    var ray_delta := difference(lit,clear)
    shafts.show()
    camera.look_at(Vector3(-910,8.25,267))
    host.sync_preview_camera_lights()
    var first := await capture(out,"upward-waves")
    # Advance the presentation clock through the supported simulation test hook.
    host.competition_test_step(2.,true)
    camera.global_position = Vector3(-900,-1,265)
    camera.look_at(Vector3(-910,8.25,267))
    host.sync_preview_camera_lights()
    var second := await capture(out,"upward-waves-later")
    var wave_delta := difference(first,second)
    print("UNDERWATER_VIEW ray_delta=",ray_delta," wave_delta=",wave_delta)
    var ok := ray_delta>.0001 and wave_delta>.001
    root.remove_child(host)
    host.free()
    await create_timer(.2).timeout
    if ok: print("UNDERWATER_VIEW_OK")
    else: push_error("Underwater transmission or wave animation is not visible")
    quit(0 if ok else 1)
