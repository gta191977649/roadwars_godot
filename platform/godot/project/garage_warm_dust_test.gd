extends SceneTree

var host: Node
var output := ""

func _initialize() -> void:
    call_deferred("run")

func frame(label: String) -> Image:
    for i in 8:
        await process_frame
        await RenderingServer.frame_post_draw
    var image := root.get_texture().get_image()
    if not output.is_empty(): image.save_png(output.path_join(label+".png"))
    return image

func verify() -> bool:
    host.graphics_test_apply({"pipeline":1,"preset":1,"glow":0},false)
    if not host.preview_frontend_screen("modify_vehicle",3.0,""): return false
    var rig := host.find_child("InteriorLighting",true,false)
    for lamp in rig.fixtures+rig.stand_lights:
        var colour: Color = lamp.light_color
        if colour.r <= colour.g or colour.g <= colour.b: return false
    var environment: Environment = host.find_child("Environment",true,false).environment
    if environment.fog_enabled or environment.ambient_light_color.r <= environment.ambient_light_color.b: return false
    var particles := rig.get_node("WorkshopDust/AirborneDust") as GPUParticles3D
    if particles.amount > 128 or particles.layers != 4: return false
    await frame("garage-warm")
    particles.speed_scale = 0.0
    host.find_child("Frontend",true,false).hide()
    var on := await frame("dust-on")
    particles.hide()
    var off := await frame("dust-off")
    var changed := 0
    var energy := 0.0
    for y in on.get_height():
        for x in on.get_width():
            var delta := on.get_pixel(x,y)-off.get_pixel(x,y)
            if maxf(delta.r,maxf(delta.g,delta.b)) > 2.0/255.0: changed += 1
            energy += delta.get_luminance()
    var fraction := float(changed)/(on.get_width()*on.get_height())
    energy /= on.get_width()*on.get_height()
    print("GARAGE_DUST_RESPONSE pixels=",changed," fraction=",fraction," mean=",energy)
    if changed < 3 or fraction > .002 or energy > .0003: return false
    if not host.preview_frontend_screen("modify_vehicle",3.0,"paint"): return false
    if host.find_child("WorkshopDust",true,false): return false
    host.graphics_test_apply({"pipeline":0},false)
    host.preview_frontend_screen("modify_vehicle",3.0,"")
    return host.find_child("WorkshopDust",true,false) == null

func run() -> void:
    root.unfocusable = true
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-output="): output = arg.trim_prefix("--capture-output=")
    if not output.is_empty(): DirAccess.make_dir_recursive_absolute(output)
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    var ok := await verify()
    root.remove_child(host)
    ok = ok and host.get_live_rids() == 0
    host.free()
    await process_frame
    print("ROADWARS_GARAGE_WARM_DUST_OK" if ok else "ROADWARS_GARAGE_WARM_DUST_FAILED")
    quit(0 if ok else 1)
