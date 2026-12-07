extends SceneTree

var host
var out := ""
var camera: Camera3D

func _initialize():
    call_deferred("run")

func frame() -> Image:
    for i in 5:
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image()

func glass_probe(layer: ShaderMaterial) -> bool:
    var viewport := SubViewport.new()
    viewport.size=Vector2i(128,128)
    viewport.own_world_3d=true
    viewport.render_target_update_mode=SubViewport.UPDATE_ALWAYS
    root.add_child(viewport)
    var eye := Camera3D.new()
    viewport.add_child(eye)
    var pane := MeshInstance3D.new()
    pane.mesh=QuadMesh.new()
    pane.mesh.size=Vector2(2,2)
    pane.position.z=-3
    var glazing := layer.duplicate() as ShaderMaterial
    glazing.next_pass=null
    glazing.set_shader_parameter("vehicle_track_glass",false)
    glazing.set_shader_parameter("has_cover",false)
    glazing.set_shader_parameter("cloud_shadow_strength",0.0)
    glazing.set_shader_parameter("whole_glass",true)
    glazing.set_shader_parameter("diffuse_map",null)
    glazing.set_shader_parameter("coverage_scale",1.0)
    glazing.set_shader_parameter("vertex_alpha_override",1.0)
    glazing.set_shader_parameter("alpha_cutoff",0.0)
    pane.material_override=glazing
    viewport.add_child(pane)
    var background := MeshInstance3D.new()
    background.mesh=QuadMesh.new()
    background.mesh.size=Vector2(4,4)
    background.position.z=-4
    var pigment := StandardMaterial3D.new()
    pigment.shading_mode=BaseMaterial3D.SHADING_MODE_UNSHADED
    background.material_override=pigment
    viewport.add_child(background)
    var samples := []
    for colour in [Color.RED,Color.BLUE]:
        pigment.albedo_color=colour
        await frame()
        samples.append(viewport.get_texture().get_image().get_pixel(64,64).srgb_to_linear())
    var sun := DirectionalLight3D.new()
    sun.light_energy=3.0
    viewport.add_child(sun)
    glazing.set_shader_parameter("vehicle_directional_specular",0.0)
    await frame()
    var overcast := viewport.get_texture().get_image().get_pixel(64,64).srgb_to_linear()
    glazing.set_shader_parameter("vehicle_directional_specular",1.0)
    await frame()
    var sunny := viewport.get_texture().get_image().get_pixel(64,64).srgb_to_linear()
    pane.visible=false
    await frame()
    var unobstructed := viewport.get_texture().get_image().get_pixel(64,64).srgb_to_linear()
    viewport.free()
    print("VEHICLE_GLASS blocked backgrounds=",samples," unobstructed=",unobstructed)
    print("VEHICLE_GLASS directional specular off=",overcast," on=",sunny)
    return (samples[0].is_equal_approx(samples[1]) and samples[0].r<.03
        and samples[0].g<.03 and samples[0].b<.03 and unobstructed.b>.8
        and sunny.r+sunny.g+sunny.b > overcast.r+overcast.g+overcast.b+.08)

func run():
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-output="): out=arg.trim_prefix("--capture-output=")
    if not out.is_empty(): DirAccess.make_dir_recursive_absolute(out)
    host=ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    var race := "--race" in OS.get_cmdline_user_args()
    if race:
        host.restart_smoke_scene()
        for i in 4: host.competition_test_step(1.0/60,true)
        var car=host.get_node("Presentation/Animal")
        camera=host.get_node("Presentation/Camera")
        var pts := []
        for name_ in ["Tire1","Tire2","Tire3","Tire4"]:
            for wheel in car.get_node(name_).find_children("*","MeshInstance3D",true,false):
                if wheel.is_visible_in_tree():
                    pts.append((wheel.global_transform*wheel.get_aabb()).get_center())
                    break
        var mid: Vector3=(pts[0]+pts[1]+pts[2]+pts[3])*.25
        var fore: Vector3=(pts[0]+pts[1]-pts[2]-pts[3]).normalized()
        var side: Vector3=(pts[1]-pts[0]).normalized()
        camera.global_position=mid+fore*2.6+side*3.6+Vector3.UP*1.45
        camera.look_at(mid+Vector3.UP*.38)
        host.sync_preview_camera_lights()
    else:
        host.preview_frontend_screen("modify_vehicle",3.0,"")
    await frame()
    var ok := true
    var glazing: ShaderMaterial
    for mesh in host.find_children("*","MeshInstance3D",true,false):
        if not mesh.is_visible_in_tree() or not mesh.mesh: continue
        var mat := mesh.get_active_material(0) as ShaderMaterial
        if not mat: continue
        if "vec4 masks = vehicle_body_finish(UV);" in mat.shader.code:
            var pane := mat.next_pass as ShaderMaterial
            ok=ok and pane!=null and pane.next_pass==null
            if pane: glazing=pane
        if "vec3 tread_slope" in mat.shader.code: ok=ok and mat.next_pass==null
    ok=ok and glazing!=null
    if glazing: ok=ok and await glass_probe(glazing)
    var capture := await frame()
    if not out.is_empty(): capture.save_png(out.path_join("race-sky.png" if race else "garage-sky.png"))
    print("VEHICLE_SKY native cubemap only, no screen-reflection passes: ",ok)
    root.remove_child(host)
    host.free()
    var drained_at := Time.get_ticks_msec()+200
    while Time.get_ticks_msec()<drained_at: await process_frame
    if ok: print("ROADWARS_REFLECTION_OK")
    quit(0 if ok else 1)
