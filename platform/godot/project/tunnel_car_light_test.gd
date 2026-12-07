extends SceneTree

var host: Node
var car: Node3D
var materials: Array[ShaderMaterial] = []
var output: String

func _initialize() -> void: call_deferred("run")

func frame() -> Image:
    for i in 8:
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image()

func difference(a: Image, b: Image) -> int:
    var changed := 0
    for y in range(0,a.get_height(),2):
        for x in range(0,a.get_width(),2):
            var d := a.get_pixel(x,y)-b.get_pixel(x,y)
            if maxf(absf(d.r),maxf(absf(d.g),absf(d.b))) > .008: changed += 1
    return changed

func run() -> void:
    output = OS.get_cmdline_user_args()[-1]
    DirAccess.make_dir_recursive_absolute(output)
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    var aa := 0 if RenderingServer.get_current_rendering_method() == "gl_compatibility" else 1
    host.graphics_test_apply({"pipeline":1,"preset":1,"render_scale":1.0,"aa":aa,"vsync":false},false)
    host.restart_smoke_scene()
    for i in 30: host.competition_test_step(.1,true)
    host.classic_graphics_debug({"Sun shafts":false})
    root.size = Vector2i(2560,1440)
    for layer in host.find_children("*","CanvasLayer",true,false): layer.hide()
    car = host.get_node("Presentation/Animal")
    var bounds := AABB()
    var first := true
    var subjects: Array[MeshInstance3D] = []
    var reference := Vector3.ZERO
    for wheel in car.get_node("Tire1").find_children("*","MeshInstance3D",true,false):
        if wheel.is_visible_in_tree():
            reference = (wheel.global_transform*wheel.get_aabb()).get_center()
            break
    for mesh in host.get_node("Presentation").find_children("*","MeshInstance3D",true,false):
        if not mesh.is_visible_in_tree() or not mesh.mesh: continue
        var box: AABB = mesh.global_transform*mesh.get_aabb()
        if box.get_center().distance_to(reference)>6.0: continue
        var receiver := false
        for i in mesh.mesh.get_surface_count():
            var mat := mesh.get_active_material(i) as ShaderMaterial
            if mat and "uniform float tunnel_road_bounce_strength" in mat.shader.code:
                receiver = true
                if mat not in materials: materials.append(mat)
        if not receiver: continue
        subjects.append(mesh)
        bounds = box if first else bounds.merge(box)
        first = false
    # Move only native display instances, including the detached damage-body LOD.
    var floor_y := -6.25
    if not materials.is_empty():
        var cover: Texture2D = materials[0].get_shader_parameter("cover_map")
        var cb: Vector4 = materials[0].get_shader_parameter("cover_bounds")
        var uv := (Vector2(-900,265)-Vector2(cb.x,cb.y))*Vector2(cb.z,cb.w)
        floor_y = cover.get_image().get_pixelv(Vector2i(uv*Vector2(cover.get_size()))).a
    var shift := Vector3(-900,floor_y+.08,265)-Vector3(bounds.get_center().x,bounds.position.y,bounds.get_center().z)
    for mesh in subjects:
        mesh.global_position += shift
    bounds.position += shift
    var camera: Camera3D = host.get_node("Presentation/Camera")
    camera.global_position = bounds.get_center()+Vector3(4.4,1.4,5.5)
    camera.look_at(bounds.get_center()+Vector3(0,.2,0))
    camera.fov = 57
    host.sync_preview_camera_lights()
    var shafts: MeshInstance3D = host.get_node("Presentation/TunnelSunShafts")
    shafts.hide()
    print("TUNNEL_CAR bounds=",bounds," subjects=",subjects.size()," materials=",materials.size())
    if not materials.is_empty():
        var mat := materials[0]
        var cover: Texture2D = mat.get_shader_parameter("cover_map")
        var cb: Vector4 = mat.get_shader_parameter("cover_bounds")
        var uv := (Vector2(-900,265)-Vector2(cb.x,cb.y))*Vector2(cb.z,cb.w)
        print("TUNNEL_CAR cover=",mat.get_shader_parameter("has_cover")," column=",cover.get_image().get_pixelv(Vector2i(uv*Vector2(cover.get_size()))))
    var seconds := 0.0
    for mesh in host.get_node("Presentation").find_children("*","MeshInstance3D",true,false):
        if not mesh.mesh: continue
        var mat := mesh.get_active_material(0) as ShaderMaterial
        if mat and "uniform float water_seconds" in mat.shader.code:
            var clock = mat.get_shader_parameter("water_seconds")
            if clock != null:
                seconds = float(clock)
    var field_seconds := seconds
    for mat in materials: mat.set_shader_parameter("tunnel_road_bounce_strength",0.0)
    var off := await frame()
    for mat in materials: mat.set_shader_parameter("tunnel_road_bounce_strength",1.0)
    var on := await frame()
    var bounce_delta := difference(off,on)
    # Trigonometric noise differs across GPU backends. A receiver can initially
    # lie in a dark patch: require a visible response within a bounded phase sweep.
    if bounce_delta <= 20:
        for phase in range(1,10):
            field_seconds = seconds+phase*1.3
            RenderingServer.global_shader_parameter_set("tunnel_beam_seconds",field_seconds)
            for mat in materials: mat.set_shader_parameter("tunnel_road_bounce_strength",0.0)
            off = await frame()
            for mat in materials: mat.set_shader_parameter("tunnel_road_bounce_strength",1.0)
            on = await frame()
            bounce_delta = difference(off,on)
            if bounce_delta > 20: break
    off.save_png(output.path_join("bounce-off.png"))
    on.save_png(output.path_join("bounce-on.png"))
    var frozen := await frame()
    var pause_delta := difference(on,frozen)
    # Only the car clock advances: changed pixels must belong to the car.
    # Clock propagation itself is covered by water_surface_test.gd.
    RenderingServer.global_shader_parameter_set("tunnel_beam_seconds",field_seconds+.4)
    var later := await frame()
    later.save_png(output.path_join("later.png"))
    var time_delta := difference(on,later)
    # Shader light input is zero at night; bounce must then contribute nothing.
    RenderingServer.global_shader_parameter_set("tunnel_beam_source",Vector3.ZERO)
    var night_on := await frame()
    var sunlight_delta := difference(later,night_on)
    for mat in materials: mat.set_shader_parameter("tunnel_road_bounce_strength",0.0)
    var night_off := await frame()
    var night_delta := difference(night_on,night_off)
    print("TUNNEL_CAR bounce=",bounce_delta," paused=",pause_delta," moving=",time_delta," night=",night_delta," sunlight=",sunlight_delta," phase=",field_seconds)
    var ok := not materials.is_empty() and bounce_delta > 20 and pause_delta < 10 and time_delta > 20 and night_delta < 10 and sunlight_delta > 20
    host.classic_graphics_debug({"enhanced":false,"view":1})
    for mesh in subjects:
        var mat := mesh.get_active_material(0) as ShaderMaterial
        if mat and "uniform float tunnel_road_bounce_strength" in mat.shader.code: ok = false
    host.free()
    var deadline := Time.get_ticks_msec()+300
    while Time.get_ticks_msec()<deadline: await process_frame
    if ok: print("ROADWARS_TUNNEL_CAR_LIGHT_OK")
    else: push_error("Tunnel road bounce, pause or night regression")
    quit(0 if ok else 1)
