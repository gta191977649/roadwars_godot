extends SceneTree

# Stock SpatialObject.msh survey: material-bearing tree, palm, shrub and cactus parts.
const EXPECTED := {
    "Badlands": 27, "City Assault": 44, "Coliseum": 24, "Dark Forest": 244,
    "Frozen Valley": 210, "Jackknife": 75, "Mountain Run": 85, "Mystic Canyon": 221,
    "RWA Speedway": 100, "Sidewinder": 188, "Underground": 70, "Venom Beach": 117
}
var host: Node
var track := "Dark Forest"
var output := ""
var clock_probe: SubViewport

func _initialize() -> void:
    call_deferred("run")

func require_ok(value: bool, message: String) -> bool:
    if not value:
        push_error(message + " on " + track)
    return value

func foliage_nodes() -> Array[MeshInstance3D]:
    var result: Array[MeshInstance3D] = []
    for node in host.get_node("Presentation").find_children("*", "MeshInstance3D", true, false):
        var mesh := node as MeshInstance3D
        if not mesh.mesh or mesh.mesh.get_surface_count() == 0:
            continue
        var mat := mesh.get_active_material(0) as ShaderMaterial
        if mat and "uniform vec2 foliage_response" in mat.shader.code:
            result.append(mesh)
    return result

func frame() -> Image:
    for i in 4:
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image()

func clock_value() -> Color:
    for i in 3:
        await process_frame
        await RenderingServer.frame_post_draw
    return clock_probe.get_texture().get_image().get_pixel(0, 0)

func canopy_luminance(image: Image) -> float:
    var value := 0.0
    var samples := 0
    for y in range(image.get_height()*.18, image.get_height()*.55, 3):
        for x in range(image.get_width()*.35, image.get_width()*.55, 3):
            var color := image.get_pixel(x, y)
            value += color.r*.213 + color.g*.715 + color.b*.072
            samples += 1
    return value / samples

func measure_gpu() -> void:
    if DisplayServer.get_name() == "headless":
        return
    var viewport := root.get_viewport_rid()
    RenderingServer.viewport_set_measure_render_time(viewport, true)
    for enabled in [false, true]:
        host.graphics_test_apply({"tree_shader": enabled}, false)
        var samples: Array[float] = []
        for i in 64:
            await process_frame
            await RenderingServer.frame_post_draw
            if i >= 16:
                samples.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport))
        samples.sort()
        print("TREE_GPU ", track, " enabled=", enabled, " median_ms=", samples[samples.size()/2])

func capture() -> bool:
    if output.is_empty() or DisplayServer.get_name() == "headless":
        return true
    DirAccess.make_dir_recursive_absolute(output)
    var trees := foliage_nodes()
    var world := host.get_node("Presentation")
    var camera := world.get_node("Camera") as Camera3D
    var scene_sun := world.get_node("Sun") as DirectionalLight3D
    var previous_sun_visible := scene_sun.visible
    scene_sun.hide()
    var sun := DirectionalLight3D.new()
    sun.light_energy = 3.0
    sun.light_color = Color(1.0, .93, .78)
    world.add_child(sun)
    trees.sort_custom(func(a: MeshInstance3D, b: MeshInstance3D) -> bool:
        return camera.global_position.distance_squared_to(a.global_position) < camera.global_position.distance_squared_to(b.global_position))
    var tree := trees[0]
    if track == "Frozen Valley":
        for candidate in trees:
            if str(candidate.get_parent().name).begins_with("708ULSprite"):
                tree = candidate
                break
    # Isolate one original card so terrain/buildings cannot hide the lighting comparison.
    var hidden: Array[MeshInstance3D] = []
    for node in world.find_children("*", "MeshInstance3D", true, false):
        if node != tree and node.visible:
            hidden.append(node)
            node.hide()
    var box := tree.mesh.get_aabb()
    var center := tree.global_transform * box.get_center()
    print("TREE_CAPTURE ", tree.get_path(), " bounds ", box, " center ", center)
    var height := clampf(box.size.y, 3.0, 18.0)
    var pose := Transform3D.IDENTITY.looking_at(Vector3(0, -.12, -1), Vector3.UP)
    pose.origin = center + Vector3(0, .2*height, height*1.7)
    var back_off := 0.0
    var back_on := 0.0
    for backlight in [false, true]:
        sun.look_at_from_position(center + Vector3(2, 4, -8 if backlight else 8), center)
        for enabled in [false, true]:
            if not host.graphics_test_apply({"tree_shader": enabled}, false):
                return false
            var material := tree.get_active_material(0) as ShaderMaterial
            material.set_shader_parameter("has_cover", false)
            material.set_shader_parameter("cloud_shadow_strength", 0.0)
            if enabled:
                var response: Vector2 = RenderingServer.shader_get_parameter_default(material.shader.get_rid(), "foliage_response")
                material.set_shader_parameter("foliage_response", Vector2(response.x, 0.0))
            camera.global_transform = pose
            var image := await frame()
            if backlight:
                if enabled:
                    back_on = canopy_luminance(image)
                else:
                    back_off = canopy_luminance(image)
            var name := ("back" if backlight else "front") + ("-on" if enabled else "-off")
            if image.save_png(output.path_join(name + ".png")) != OK:
                return false
    sun.light_energy = 0.0
    var shaded := await frame()
    if shaded.save_png(output.path_join("no-direct-light.png")) != OK:
        return false
    print("TREE_TRANSMISSION ", track, " off=", back_off, " on=", back_on, " unlit=", canopy_luminance(shaded))
    if not require_ok(back_on > back_off + .0002 and canopy_luminance(shaded) < back_on, "Backlight transmission did not respond to light"):
        return false
    for node in hidden:
        node.show()
    sun.free()
    scene_sun.visible = previous_sun_visible
    return true

func verify() -> bool:
    if not host.graphics_test_apply({"pipeline": 1, "tree_shader": true}, false):
        return false
    host.restart_smoke_scene()
    if not host.competition_test_step(.1, true):
        return false
    var nodes := foliage_nodes()
    print("TREE_COVERAGE ", track, " ", nodes.size())
    if not require_ok(nodes.size() == EXPECTED[track], "Unexpected vegetation coverage"):
        return false
    for node in nodes:
        var arrays: Array = node.mesh.surface_get_arrays(0)
        var weights: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV2]
        var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
        var minimum_y: float = vertices[0].y
        for vertex in vertices:
            minimum_y = minf(minimum_y, vertex.y)
        if not require_ok(node.mesh.get_custom_aabb().position.y < minimum_y - .24, "Missing wind bounds"):
            return false
        var shader := (node.get_active_material(0) as ShaderMaterial).shader.code
        if "MODELVIEW_MATRIX = VIEW_MATRIX * mat4" in shader:
            var radius := 0.0
            for vertex in vertices:
                radius = maxf(radius, Vector2(vertex.x, vertex.z).length())
            var bounds: AABB = node.mesh.get_custom_aabb()
            if not require_ok(bounds.position.x < -radius - .24 and bounds.end.x > radius + .24, "Wind bounds lost billboard rotation"):
                return false
        if not require_ok(weights.size() == vertices.size(), "Missing wind metadata"):
            return false
        var low := 1.0
        var high := 0.0
        for weight in weights:
            low = minf(low, weight.x)
            high = maxf(high, weight.x)
            if not require_ok(weight.y > 0.0, "Invalid vegetation height"):
                return false
        if not require_ok(is_zero_approx(low) and is_equal_approx(high, 1.0), "Unanchored vegetation"):
            return false
    var native := DisplayServer.get_name() != "headless"
    if native:
        clock_probe = SubViewport.new()
        clock_probe.size = Vector2i(1, 1)
        clock_probe.render_target_update_mode = SubViewport.UPDATE_ALWAYS
        root.add_child(clock_probe)
        var rect := ColorRect.new()
        rect.size = Vector2.ONE
        var shader := Shader.new()
        shader.code = "shader_type canvas_item; global uniform float foliage_seconds; void fragment() { COLOR=vec4(fract(foliage_seconds*.5),0.0,0.0,1.0); }"
        var material := ShaderMaterial.new()
        material.shader = shader
        rect.material = material
        clock_probe.add_child(rect)
    var frozen := await clock_value() if native else Color.BLACK
    for i in 3:
        await process_frame
        if not host.competition_test_step(0.0, false):
            return false
        if native and not require_ok(await clock_value() == frozen, "Paused foliage advanced"):
            return false
    if not host.competition_test_step(.2, true):
        return false
    if native and not require_ok(await clock_value() != frozen, "Foliage clock did not advance"):
        return false
    var unaffected := {}
    for node in host.get_node("Presentation").find_children("*", "MeshInstance3D", true, false):
        if not node.mesh or node.mesh.get_surface_count() == 0:
            continue
        var material := node.get_active_material(0) as ShaderMaterial
        if material and "uniform vec2 foliage_response" not in material.shader.code:
            unaffected[material] = [material.shader, material.next_pass]
    for preset in [0, 1, 2]:
        if not host.graphics_test_apply({"preset": preset, "tree_shader": false}, false):
            return false
        if not require_ok(foliage_nodes().is_empty(), "Disabled shader remained active"):
            return false
        if not host.graphics_test_apply({"tree_shader": true}, false):
            return false
        if not require_ok(foliage_nodes().size() == nodes.size(), "Live switch lost vegetation"):
            return false
        for material in unaffected:
            if not require_ok(material.shader == unaffected[material][0] and material.next_pass == unaffected[material][1], "Tree toggle changed another material"):
                return false
    if "--measure" in OS.get_cmdline_user_args():
        await measure_gpu()
    host.classic_graphics_debug({"enhanced": false, "view": 1})
    if not require_ok(foliage_nodes().is_empty(), "Original view uses new foliage shader"):
        return false
    host.classic_graphics_debug({"enhanced": true, "view": 0})
    if not require_ok(foliage_nodes().size() == nodes.size(), "Enhanced view lost vegetation"):
        return false
    if not await capture():
        return false
    host.restart_smoke_scene()
    return require_ok(foliage_nodes().size() == nodes.size(), "Scene reload lost vegetation")

func run() -> void:
    root.unfocusable = true
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--race-track="):
            track = arg.trim_prefix("--race-track=")
        if arg.begins_with("--capture-output="):
            output = arg.trim_prefix("--capture-output=")
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    var ok := await verify()
    root.remove_child(host)
    ok = require_ok(host.get_live_rids() == 0, "Foliage lifecycle leaked RIDs") and ok
    host.free()
    if clock_probe:
        clock_probe.free()
    await process_frame
    if ok:
        print("ROADWARS_TREE_SHADER_OK ", track)
    quit(0 if ok else 1)
