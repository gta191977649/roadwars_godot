extends SceneTree
# Platform-only GPU startup fixture. No original assets or game startup is executed.
func _initialize() -> void:
    call_deferred("probe")

func probe() -> void:
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--require-resource="):
            var resource := argument.trim_prefix("--require-resource=")
            if not ResourceLoader.exists(resource):
                push_error("Missing packaged rendering resource: "+resource)
                quit(1)
                return
    var scene := Node3D.new()
    root.add_child(scene)
    var camera := Camera3D.new()
    scene.add_child(camera)
    camera.current = true
    var shader := Shader.new()
    shader.code = "shader_type spatial; render_mode unshaded; void fragment() { ALBEDO = vec3(0.25, 0.5, 0.75); }"
    var material := ShaderMaterial.new()
    material.shader = shader
    var mesh := ArrayMesh.new()
    var arrays := []
    arrays.resize(Mesh.ARRAY_MAX)
    arrays[Mesh.ARRAY_VERTEX] = PackedVector3Array([Vector3(-1,-1,-2), Vector3(0,1,-2), Vector3(1,-1,-2)])
    mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
    mesh.surface_set_material(0, material)
    var instance := MeshInstance3D.new()
    instance.mesh = mesh
    scene.add_child(instance)
    for frame in range(4):
        await process_frame
        await RenderingServer.frame_post_draw
    var image := root.get_texture().get_image()
    var rendered := false
    if image != null and not image.is_empty():
        var center := image.get_pixel(image.get_width() / 2, image.get_height() / 2)
        # Require the known blue/green/red ordering, rather than accepting a cleared viewport.
        rendered = center.b > center.g + 0.06 and center.g > center.r + 0.06 and center.r > 0.1
    if rendered:
        for argument in OS.get_cmdline_user_args():
            if argument.begins_with("--graphics-probe-output="):
                var file := FileAccess.open(argument.trim_prefix("--graphics-probe-output="), FileAccess.WRITE)
                if file:
                    file.store_string(RenderingServer.get_current_rendering_driver_name())
                    file.close()
    scene.free()
    if rendered:
        print("ROADWARS_NATIVE_SCENE_PROBE_OK")
    quit(0 if rendered else 1)
