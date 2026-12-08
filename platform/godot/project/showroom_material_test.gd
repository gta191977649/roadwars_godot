extends SceneTree

var host
var output := ""

func _initialize() -> void:
    call_deferred("run")

func check(value: bool, message: String) -> bool:
    if not value:
        push_error(message)
        quit(1)
    return value

func step(command: String) -> bool:
    return check(host.frontend_test_step(0,"") and host.frontend_test_step(.31,command),
        "Showroom navigation failed: "+command)

func select_row(index: int) -> bool:
    for attempt in 12:
        var selected: int=host.get_competition_state().get("garage_selected",-1)
        if selected==index: return true
        if not step("down" if selected<index else "up"): return false
    return check(false,"Showroom row selection failed")

func frame() -> Image:
    for i in 5:
        await process_frame
        await RenderingServer.frame_post_draw
    return root.get_texture().get_image()

func normal_probe(source: ShaderMaterial) -> bool:
    var viewport := SubViewport.new()
    viewport.size=Vector2i(192,192)
    viewport.own_world_3d=true
    viewport.render_target_update_mode=SubViewport.UPDATE_ALWAYS
    root.add_child(viewport)
    viewport.add_child(Camera3D.new())
    var plane := MeshInstance3D.new()
    plane.mesh=QuadMesh.new()
    plane.mesh.size=Vector2(2,2)
    plane.position.z=-3
    var material := source.duplicate() as ShaderMaterial
    material.next_pass=null
    plane.material_override=material
    viewport.add_child(plane)
    var light := OmniLight3D.new()
    light.position=Vector3(.9,1,-1)
    light.omni_range=6
    light.light_energy=1.5
    viewport.add_child(light)
    material.set_shader_parameter("showroom_detail_strength",0.0)
    for i in 5:
        await process_frame
        await RenderingServer.frame_post_draw
    var flat := viewport.get_texture().get_image()
    material.set_shader_parameter("showroom_detail_strength",.8)
    for i in 5:
        await process_frame
        await RenderingServer.frame_post_draw
    var detailed := viewport.get_texture().get_image()
    var changed := 0
    for y in range(40,152):
        for x in range(40,152):
            var delta := detailed.get_pixel(x,y)-flat.get_pixel(x,y)
            if max(abs(delta.r),max(abs(delta.g),abs(delta.b)))>.004: changed+=1
    detailed.save_png(output.path_join("weapon-normal-probe.png"))
    viewport.free()
    print("SHOWROOM_NORMAL changed pixels=",changed)
    return check(changed>8,"Generated normal map did not affect actual GPU lighting")

func transmission_probe(source: ShaderMaterial) -> float:
    var viewport := SubViewport.new()
    viewport.size=Vector2i(64,64)
    viewport.own_world_3d=true
    viewport.render_target_update_mode=SubViewport.UPDATE_ALWAYS
    root.add_child(viewport)
    viewport.add_child(Camera3D.new())
    var pane := MeshInstance3D.new()
    pane.mesh=QuadMesh.new()
    pane.mesh.size=Vector2(2,2)
    pane.position.z=-3
    var fixture := source.duplicate() as ShaderMaterial
    var white := Image.create(2,2,false,Image.FORMAT_RGBA8)
    white.fill(Color.WHITE)
    # Isolate material transmission from transparent holes in the source alpha atlas.
    fixture.set_shader_parameter("diffuse_map",ImageTexture.create_from_image(white))
    pane.material_override=fixture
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
        for i in 5:
            await process_frame
            await RenderingServer.frame_post_draw
        samples.append(viewport.get_texture().get_image().get_pixel(32,32).srgb_to_linear())
    viewport.free()
    return .5*((samples[0].r-samples[1].r)+(samples[1].b-samples[0].b))

func run() -> void:
    root.unfocusable=true
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-output="): output=arg.trim_prefix("--capture-output=")
    host=ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    host.restart_smoke_scene()
    for page in 6:
        if host.get_frontend_screen()=="main_menu": break
        if not step("accept"): return
    for command in ["right","accept","accept","down","accept","accept"]:
        if not step(command): return
    for tick in 240:
        if host.get_frontend_screen()!="loading": break
        if not host.frontend_test_step(.05,""): return
    if not check(host.get_frontend_screen()=="modify_vehicle","Garage unavailable"): return
    var garage := await frame()
    garage.save_png(output.path_join("garage-inactive-equipment.png"))
    if not select_row(5) or not step("accept") or not select_row(0): return
    var colours := {}
    var probed := false
    for paint in 6:
        for tick in 160:
            if not host.frontend_test_step(.05,""): return
        var image := await frame()
        var liquid: MeshInstance3D
        var bottle: ShaderMaterial
        var metals := 0
        for node in host.find_children("*","MeshInstance3D",true,false):
            if not node.is_visible_in_tree() or not node.mesh: continue
            var mat := node.get_active_material(0) as ShaderMaterial
            if not mat: continue
            if "float pigment_peak" in mat.shader.code: liquid=node
            if "float bottle_edge" in mat.shader.code: bottle=mat
            if "uniform sampler2D showroom_normal_map" in mat.shader.code:
                var normal=mat.get_shader_parameter("showroom_normal_map")
                var orm=mat.get_shader_parameter("showroom_orm_map")
                if not check(normal is Texture2D and orm is Texture2D
                    and normal.get_width()==256 and orm.get_width()==256,
                    "Weapon PBR normal/ORM resources missing"): return
                metals+=1
                if not probed:
                    if not await normal_probe(mat): return
                    probed=true
        if not check(liquid!=null and bottle!=null,"Liquid/container material roles missing"): return
        if not check(metals>=2,"Spray gun body/barrel PBR materials missing"): return
        if not check(bottle.next_pass==null and bottle.render_priority==1
            and "depth_draw_never" in bottle.shader.code,"Bottle occludes its fill or uses smoked car glass"): return
        var mat := liquid.get_active_material(0) as ShaderMaterial
        if not check("depth_draw_never" in mat.shader.code,"Translucent fill writes opaque depth"): return
        if paint==0:
            var liquid_transmission: float=await transmission_probe(mat)
            var glass_transmission: float=await transmission_probe(bottle)
            print("SHOWROOM_TRANSMISSION liquid=",liquid_transmission," glass=",glass_transmission)
            if not check(liquid_transmission>.05 and liquid_transmission<.5
                and glass_transmission>.65 and glass_transmission>liquid_transmission+.3,
                "Liquid/container transmission is not distinct"): return
        var tint=mat.get_shader_parameter("tint")
        colours[str(tint)]=true
        print("SHOWROOM_PAINT ",paint," tint=",tint)
        image.save_png(output.path_join("paint-%d.png" % paint))
        if not step("right"): return
    if not check(colours.size()==6,"Paint selection did not update all six liquid colours"): return
    host.graphics_test_apply({"pipeline":0,"preset":1},false)
    await frame()
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    await frame()
    var restored := false
    for node in host.find_children("*","MeshInstance3D",true,false):
        if not node.is_visible_in_tree() or not node.mesh: continue
        var mat := node.get_active_material(0) as ShaderMaterial
        if mat and "uniform sampler2D showroom_normal_map" in mat.shader.code:
            restored=mat.get_shader_parameter("showroom_normal_map") is Texture2D
            if not check(restored,"Mode switch lost the weapon PBR maps"): return
    if not check(restored,"Enhanced mode did not restore weapon PBR"): return
    root.remove_child(host)
    if not check(host.get_live_rids()==0,"Showroom retained native resources"): return
    host.free()
    var until := Time.get_ticks_msec()+200
    while Time.get_ticks_msec()<until: await process_frame
    print("ROADWARS_SHOWROOM_MATERIAL_OK")
    quit()
