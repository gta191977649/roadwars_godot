extends SceneTree

func _initialize() -> void:
    call_deferred("run_test")

func read_frame() -> Image:
    for tick in range(8):
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image()

func sample_luminance(image: Image, u: float, v: float) -> float:
    return image.get_pixel(int(image.get_width()*u), int(image.get_height()*v)).get_luminance()

func run_test() -> void:
    var host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    if not host.graphics_test_apply({"pipeline": 1, "preset": 1}, false):
        quit(1)
        return
    host.restart_smoke_scene()
    var world: Node3D = host.get_node("Presentation")
    var camera: Camera3D = world.get_node("Camera")
    var sun: DirectionalLight3D = world.get_node("Sun")
    var eye := Vector3(0, 150, 0)
    var direction := sun.global_transform.basis.z.normalized()
    camera.global_position = eye
    camera.look_at(eye + direction)
    var open := await read_frame()
    var blocker := MeshInstance3D.new()
    var box := BoxMesh.new()
    box.size = Vector3(1.6, 1.6, 0.4)
    blocker.mesh = box
    var dark := StandardMaterial3D.new()
    dark.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    dark.albedo_color = Color(0.015, 0.015, 0.015)
    blocker.material_override = dark
    camera.add_child(blocker)
    blocker.position = Vector3(0, 0, -12)
    var blocked := await read_frame()
    var before := sample_luminance(open, 0.5, 0.5)
    var after := sample_luminance(blocked, 0.5, 0.5)
    var sky := sample_luminance(open, 0.6, 0.5)
    print("SUN_OCCLUSION open=", before, " blocked=", after, " adjacent_sky=", sky)
    root.remove_child(host)
    host.free()
    if before < sky or before-after < 0.3:
        push_error("Directional light and visible disk or opaque sun occlusion mismatch")
        quit(1)
        return
    print("ROADWARS_SUN_OCCLUSION_OK")
    quit()
