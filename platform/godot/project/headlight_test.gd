extends SceneTree

var output := ""

func _initialize() -> void:
    call_deferred("run")

func check(value: bool, message: String) -> bool:
    if not value:
        push_error(message)
        quit(1)
    return value

func frame(viewport: Viewport) -> Image:
    for i in 6:
        await process_frame
        await RenderingServer.frame_post_draw
    return viewport.get_texture().get_image()

func change(a: Image,b: Image) -> float:
    var positive := 0.0
    for y in range(0,a.get_height(),2):
        for x in range(0,a.get_width(),2):
            var delta := b.get_pixel(x,y)-a.get_pixel(x,y)
            positive+=maxf(0.0,maxf(delta.r,maxf(delta.g,delta.b)))
    return positive

func bright_area(image: Image) -> int:
    var count := 0
    for y in range(68,132):
        for x in range(128,192):
            var colour := image.get_pixel(x,y)
            if maxf(colour.r,maxf(colour.g,colour.b))>.15: count+=1
    return count

func fixture() -> bool:
    var viewport := SubViewport.new()
    viewport.size=Vector2i(320,200)
    viewport.own_world_3d=true
    viewport.render_target_update_mode=SubViewport.UPDATE_ALWAYS
    root.add_child(viewport)
    var world := Node3D.new()
    viewport.add_child(world)
    var camera := Camera3D.new()
    world.add_child(camera)
    var weather := preload("res://weather_lights.gd").new()
    world.add_child(weather)
    weather.initialize(camera)
    weather.configure_garage()
    var source := MeshInstance3D.new()
    var quad := QuadMesh.new()
    quad.size=Vector2(.24,.24)
    source.mesh=quad
    source.position.z=-5
    world.add_child(source)
    source.look_at(camera.position)
    weather.add_emitter(source)
    weather._process(0.0)
    var sprite: MeshInstance3D=weather.emitters[source].sprites[0].node
    sprite.set_instance_shader_parameter("headlight_brightness",1.0)
    var baseline := await frame(viewport)
    sprite.set_instance_shader_parameter("headlight_brightness",2.0)
    var frontal := await frame(viewport)
    var open_core := frontal.get_pixel(160,100).r
    frontal.save_png(output.path_join("fixture-front.png"))
    camera.position=Vector3(0,0,-10)
    camera.look_at(source.position)
    weather._process(0.0)
    var rear := await frame(viewport)
    var rear_core := rear.get_pixel(160,100).r
    if not check(weather.find_children("HeadlampBeam*","MeshInstance3D",true,false).is_empty(),
            "Headlights must not add an independent light-beam volume"): return false
    camera.position=Vector3.ZERO
    camera.rotation=Vector3.ZERO
    weather.options["Enhanced coronas"]=true
    weather.options["Headlight projection"]=true
    weather._process(0.0)
    var blocker := MeshInstance3D.new()
    var box := BoxMesh.new()
    box.size=Vector3(4,4,.1)
    blocker.mesh=box
    blocker.position.z=-.25
    var black := StandardMaterial3D.new()
    black.shading_mode=BaseMaterial3D.SHADING_MODE_UNSHADED
    black.albedo_color=Color.BLACK
    blocker.material_override=black
    world.add_child(blocker)
    var occluded := await frame(viewport)
    var blocked_core := occluded.get_pixel(160,100).r
    occluded.save_png(output.path_join("fixture-blocked.png"))
    print("HEADLIGHT_FIXTURE core=",open_core," blocked=",blocked_core," rear=",rear_core,
        " bright pixels before=",bright_area(baseline)," after=",bright_area(frontal))
    var forward := RenderingServer.get_current_rendering_method()=="forward_plus"
    var ok := check(not forward or (open_core>.9 and blocked_core<open_core*.1 and rear_core<open_core*.1
        and bright_area(frontal)>bright_area(baseline)*1.3),
        "Headlight core, facing or depth occlusion failed")
    viewport.free()
    return ok

func run() -> void:
    root.unfocusable=true
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--capture-output="): output=argument.trim_prefix("--capture-output=")
    if not check(not output.is_empty(),"Headlight captures require an output directory"): return
    if not await fixture(): return
    var host=ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    var race := "--race" in OS.get_cmdline_user_args()
    if race:
        for i in 4: host.competition_test_step(1.0/60.0,true)
    elif not check(host.preview_frontend_screen("modify_vehicle",3.0,""),"Garage preview failed"): return
    await frame(root)
    var rigs: Array = host.find_children("WeatherLights" if race else "VehicleHeadlights","Node3D",true,false)
    if not check(rigs.size()==1,"Missing headlight rig"): return
    var rig=rigs[0]
    if not check(host.find_children("HeadlampBeam*","MeshInstance3D",true,false).is_empty(),
            "Vehicle scene added unwanted beam geometry"): return
    var lamps := []
    for mesh in rig.emitters:
        if not mesh.is_visible_in_tree(): continue
        for emitter in rig.emitters[mesh].sprites: lamps.append(emitter.node)
    if not check(lamps.size()>=2,"Original lamp islands were not attached"): return
    var centre := Vector3.ZERO
    for lamp in lamps: centre+=lamp.global_position/lamps.size()
    var forward: Vector3=-lamps[0].global_basis.z.normalized()
    var side: Vector3=lamps[0].global_basis.x.normalized()
    var camera := root.get_camera_3d()
    camera.global_position=centre+forward*4.2+side*2.0+Vector3.UP*.8
    camera.look_at(centre+forward*.6)
    host.sync_preview_camera_lights()
    rig._process(0.0)
    var enabled := await frame(root)
    enabled.save_png(output.path_join("race-headlights.png" if race else "garage-headlights.png"))
    var lit := 0
    for spot in rig.spots:
        if spot.visible: lit+=1
    if not check(lit>=2,"Headlight projection pool did not follow visible lamps"): return
    rig.disable()
    var disabled := await frame(root)
    var difference := change(disabled,enabled)
    print("HEADLIGHT_ASSETS scene=", "race" if race else "garage", " lamps=",lamps.size()," lit=",lit," delta=",difference)
    if RenderingServer.get_current_rendering_method()=="forward_plus":
        if not check(difference>1.0,"Headlight effects did not change the real vehicle image"): return
    else:
        for mesh in rig.emitters:
            if not check(mesh.material_override==rig.emitters[mesh].original_material,
                    "Compatibility did not preserve original lamp materials"): return
    root.remove_child(host)
    if not check(host.get_live_rids()==0,"Headlight rig retained native scene resources"): return
    host.free()
    var drained_at := Time.get_ticks_msec()+200
    while Time.get_ticks_msec()<drained_at: await process_frame
    print("ROADWARS_HEADLIGHT_OK")
    quit()
