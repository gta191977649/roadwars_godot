extends SceneTree

var host
var camera: Camera3D
var weather
var out := ""
var viewport: RID

func _initialize():
    call_deferred("run")

func wait_draw(frames: int):
    for i in range(frames):
        await process_frame
        await RenderingServer.frame_post_draw

func snapshot(label: String):
    await wait_draw(16)
    var times := PackedFloat32Array()
    for i in range(45):
        await wait_draw(1)
        times.append(RenderingServer.viewport_get_measured_render_time_gpu(viewport))
    times.sort()
    print("VFX_FRAME ",label," median_gpu_ms=",times[22]," p95_ms=",times[42])
    if not out.is_empty():
        var err := root.get_texture().get_image().save_png(out.path_join(label+".png"))
        if err != OK: push_error("Screenshot failed at "+label)

func phase(name_: String, flags: Dictionary):
    var off := {}
    for key in flags: off[key] = false
    host.classic_graphics_debug(off)
    await snapshot(name_+"-off")
    host.classic_graphics_debug(flags)
    await snapshot(name_+"-on")

func central_luminance() -> float:
    var img := root.get_texture().get_image()
    var centre := img.get_size()/2
    var sum := 0.0
    for y in range(-52,52,2):
        for x in range(-52,52,2):
            sum += img.get_pixelv(centre+Vector2i(x,y)).get_luminance()
    return sum

# Frame the tire event itself. The first car to skid can be an opponent outside
# the player's chase camera. Read the already-submitted race particles for this capture.
func capture_skid(world: Node3D) -> bool:
    var centers: Array[Vector3] = []
    await wait_draw(2)
    for node in world.find_children("*","GPUParticles3D",true,false):
        if not node.visible or not node.material_override: continue
        if not node.material_override.shader.code.contains("if (medium == 0) medium = 1;"): continue
        var proc := node.process_material as ShaderMaterial
        var slots: PackedVector4Array = RenderingServer.material_get_param(proc.get_rid(),"slot_data")
        var positions: PackedVector4Array = RenderingServer.material_get_param(proc.get_rid(),"slot_position")
        var colors: PackedVector4Array = RenderingServer.material_get_param(proc.get_rid(),"slot_color")
        for i in slots.size():
            if slots[i].x>0 and int(slots[i].w) in [2,12] and colors[i].w>.10:
                centers.append(Vector3(positions[i].x,positions[i].y,positions[i].z))
    if centers.size()<4: return false
    var best := centers[0]
    var highest := 0
    for center in centers:
        var neighbours := 0
        for other in centers:
            if center.distance_squared_to(other)<25: neighbours+=1
        if neighbours>highest:
            highest=neighbours
            best=center
    var previous := camera.global_transform
    var nearest := INF
    var subject := best
    for racer in world.get_children():
        var wheel := racer.get_node_or_null("Tire3")
        if not wheel: continue
        for mesh in wheel.find_children("*","MeshInstance3D",true,false):
            if not mesh.is_visible_in_tree(): continue
            var bounds: AABB = mesh.global_transform*mesh.get_aabb()
            var center := bounds.get_center()
            var d := center.distance_squared_to(best)
            if d<nearest:
                nearest=d
                subject=center
            break
    if nearest > 144.0: subject=best
    var toward_car := subject-best
    toward_car.y=0
    var forward := toward_car.normalized() if toward_car.length()>0.5 else -previous.basis.z.normalized()
    var focus := best.lerp(subject,.18)+Vector3.UP*.60
    camera.global_position = best-forward*6.5+forward.cross(Vector3.UP)*4.5+Vector3.UP*1.75
    camera.look_at(focus)
    host.sync_preview_camera_lights()
    host.set_particles_visible(false)
    await wait_draw(10)
    var clear := root.get_texture().get_image()
    host.set_particles_visible(true)
    await wait_draw(10)
    var smoke := root.get_texture().get_image()
    if not out.is_empty():
        clear.save_png(out.path_join("skid-clear.png"))
        smoke.save_png(out.path_join("skid-volume.png"))
    var diff := 0.0
    for y in range(smoke.get_height()/4,smoke.get_height()*3/4,3):
        for x in range(smoke.get_width()/4,smoke.get_width()*3/4,3):
            diff+=absf(clear.get_pixel(x,y).get_luminance()-smoke.get_pixel(x,y).get_luminance())
    camera.global_transform = previous
    print("VFX_SKID nearby=",highest," pixel_delta=",diff)
    return diff>1.0

# Peak contrast and horizontal RMS width relative to the unoccupied test volume.
func plume_profile(frame: Image, backdrop: Image) -> Vector2:
    var center := frame.get_size()/2
    var peak := 0.0
    var weight := 0.0
    var moment := 0.0
    for y in range(center.y-140,center.y+140,3):
        for x in range(center.x-180,center.x+180,3):
            var contrast := maxf(0,frame.get_pixel(x,y).get_luminance()-backdrop.get_pixel(x,y).get_luminance())
            peak = maxf(peak,contrast)
            weight += contrast
            moment += contrast*(x-center.x)*(x-center.x)
    return Vector2(peak,sqrt(moment/maxf(weight,.00001)))

func weapon_palette_test(at: Vector3) -> bool:
    var pool: GPUParticles3D
    for node in host.find_children("*","GPUParticles3D",true,false):
        var mat := node.material_override as ShaderMaterial
        if mat and node.amount>=4 and mat.get_shader_parameter("atlas_v").x < .4:
            pool=node
            break
    if not pool: return false
    var proc := pool.process_material as ShaderMaterial
    var saved := {}
    for key in ["slot_position","slot_color","slot_data"]:
        saved[key]=proc.get_shader_parameter(key)
    var bounds := pool.visibility_aabb
    var visible_before := pool.visible
    var emitting_before := pool.emitting
    var pos := PackedVector4Array()
    var col := PackedVector4Array()
    var data := PackedVector4Array()
    pos.resize(pool.amount)
    col.resize(pool.amount)
    data.resize(pool.amount)
    for i in 4:
        pos[i]=Vector4(at.x+(i-1.5)*1.55,at.y,at.z,0)
        col[i]=Vector4(1,1,1,1)
        data[i]=Vector4(1.3,i,i,10)
    proc.set_shader_parameter("slot_position",pos)
    proc.set_shader_parameter("slot_color",col)
    proc.set_shader_parameter("slot_data",data)
    pool.visibility_aabb=AABB(at-Vector3.ONE*5,Vector3.ONE*10)
    pool.visible=true
    pool.emitting=true
    RenderingServer.particles_request_process(pool.get_base())
    await wait_draw(10)
    var shot := root.get_texture().get_image()
    var colours: Array[Color]=[]
    for i in 4:
        var pixel := camera.unproject_position(Vector3(pos[i].x,pos[i].y,pos[i].z))
        # The centre can approach white. Check the brightest coloured halo within
        # this isolated lobe, where the original cells carry their identifying hue.
        var representative := Color.BLACK
        var best := 0.0
        for y in range(-24,25,2):
            for x in range(-24,25,2):
                var c := shot.get_pixelv(Vector2i(pixel)+Vector2i(x,y))
                var chroma := maxf(c.r,maxf(c.g,c.b))-minf(c.r,minf(c.g,c.b))
                if chroma>best:
                    best=chroma
                    representative=c
        colours.append(representative)
    if not out.is_empty(): shot.save_png(out.path_join("weapon-palette.png"))
    for key in saved: proc.set_shader_parameter(key,saved[key])
    pool.visibility_aabb=bounds
    pool.visible=visible_before
    pool.emitting=emitting_before
    print("VFX_WEAPON_ATLAS ",colours)
    return colours[0].b>colours[0].r+.12 and colours[1].r>colours[1].b+.12 and colours[2].r>colours[2].g+.12 and colours[3].b>colours[3].r+.12

func volume_intersection_test() -> bool:
    var camera_pose := camera.global_transform
    var at := Vector3(0,200,-10)
    camera.global_position = at + Vector3.BACK*10
    camera.look_at(at)
    var wall := MeshInstance3D.new()
    var box := BoxMesh.new()
    box.size = Vector3(25,20,0.2)
    wall.mesh = box
    var dark := StandardMaterial3D.new()
    dark.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    dark.albedo_color = Color(.025,.025,.025)
    wall.material_override = dark
    root.add_child(wall)
    wall.global_position = at + Vector3.FORWARD*4
    var pool: GPUParticles3D
    for node in host.find_children("*","GPUParticles3D",true,false):
        var mat := node.material_override as ShaderMaterial
        if mat and mat.shader.code.contains("if (medium == 0) medium = 1;"):
            pool = node
            break
    if not pool: return false
    # Direct GPU slot edits exercise the ray-marched fallback. The native smoke
    # fixture separately checks shared froxel depth clipping and local lighting.
    var froxel_draw = pool.material_override.get_shader_parameter("froxel_smoke")
    pool.material_override.set_shader_parameter("froxel_smoke",false)
    var proc := pool.process_material as ShaderMaterial
    var saved := {}
    for key in ["slot_position","slot_color","slot_data"]:
        saved[key] = proc.get_shader_parameter(key)
    var was_visible := pool.visible
    var bounds := pool.visibility_aabb
    var was_emitting := pool.emitting
    pool.visibility_aabb = AABB(at-Vector3.ONE*5, Vector3.ONE*10)
    var pos := PackedVector4Array()
    var col := PackedVector4Array()
    var slots := PackedVector4Array()
    pos.resize(pool.amount)
    col.resize(pool.amount)
    slots.resize(pool.amount)
    pos[0] = Vector4(at.x,at.y-0.5,at.z,1)
    col[0] = Vector4(.72,.74,.76,1)
    slots[0] = Vector4(3,0,0,2)
    proc.set_shader_parameter("slot_position",pos)
    proc.set_shader_parameter("slot_color",col)
    proc.set_shader_parameter("slot_data",slots)
    pool.hide()
    await wait_draw(8)
    var base := central_luminance()
    var backdrop := root.get_texture().get_image()
    pool.show()
    pool.emitting = true
    RenderingServer.particles_request_process(pool.get_base())
    await wait_draw(10)
    var full := central_luminance()-base
    var fresh_smoke := root.get_texture().get_image()
    var fresh := plume_profile(fresh_smoke,backdrop)
    if not out.is_empty(): fresh_smoke.save_png(out.path_join("smoke-fresh.png"))
    var lamp := OmniLight3D.new()
    lamp.omni_range = 9
    lamp.light_energy = 12
    lamp.light_color = Color(1,.75,.46)
    root.add_child(lamp)
    lamp.global_position = at+Vector3(-2,1.5,1)
    await wait_draw(8)
    var illuminated := central_luminance()-base
    if not out.is_empty(): root.get_texture().get_image().save_png(out.path_join("lit-smoke.png"))
    lamp.hide()
    wall.global_position = at
    await wait_draw(8)
    var partial := central_luminance()-base
    wall.global_position = at+Vector3.BACK*3
    await wait_draw(8)
    var blocked := central_luminance()-base
    wall.global_position = at + Vector3.FORWARD*4
    slots[0].w = 6 # The flame medium from damage, impacts and flame streams.
    proc.set_shader_parameter("slot_data",slots)
    RenderingServer.particles_request_process(pool.get_base())
    await wait_draw(10)
    var flame := root.get_texture().get_image()
    var core := flame.get_pixelv(flame.get_size()/2)
    var warm_edges := 0
    for y in range(flame.get_height()/4,flame.get_height()*3/4,4):
        for x in range(flame.get_width()/4,flame.get_width()*3/4,4):
            var pixel := flame.get_pixel(x,y)
            if pixel.r>.55 and pixel.r>pixel.b+.15: warm_edges+=1
    if not out.is_empty(): flame.save_png(out.path_join("flame-volume.png"))
    pos[0].y = at.y
    proc.set_shader_parameter("slot_position",pos)
    slots[0].w = 8 # Nitrous jet
    proc.set_shader_parameter("slot_data",slots)
    RenderingServer.particles_request_process(pool.get_base())
    await wait_draw(10)
    var boost := root.get_texture().get_image()
    var jet_core := boost.get_pixelv(boost.get_size()/2)
    var jet_edge_samples := 0
    for y in range(boost.get_height()/4,boost.get_height()*3/4,4):
        for x in range(boost.get_width()/4,boost.get_width()*3/4,4):
            var pixel := boost.get_pixel(x,y)
            if pixel.b>pixel.r+.23 and pixel.b>pixel.g+.12 and pixel.b-backdrop.get_pixel(x,y).b>.15:
                jet_edge_samples+=1
    var jet_ok := jet_core.g>.80 and jet_core.b>.90 and jet_core.b>=jet_core.r and jet_edge_samples>=10
    if not out.is_empty(): boost.save_png(out.path_join("nitrous-volume.png"))
    pos[0].y = at.y-.5
    proc.set_shader_parameter("slot_position",pos)
    slots[0].w = 2
    col[0].w = .45
    proc.set_shader_parameter("slot_data",slots)
    proc.set_shader_parameter("slot_color",col)
    RenderingServer.particles_request_process(pool.get_base())
    await wait_draw(10)
    var late := root.get_texture().get_image()
    var dispersed := plume_profile(late,backdrop)
    if not out.is_empty(): late.save_png(out.path_join("smoke-dispersing.png"))
    print("VFX_ART jet_core=",jet_core," blue_edge_samples=",jet_edge_samples," fresh=",fresh," dispersed=",dispersed)
    pool.hide()
    var palette_ok := await weapon_palette_test(at)
    var art_ok := palette_ok and jet_ok and dispersed.x < fresh.x*.8 and dispersed.y > fresh.y*1.15
    for key in saved: proc.set_shader_parameter(key,saved[key])
    pool.material_override.set_shader_parameter("froxel_smoke",froxel_draw)
    pool.visibility_aabb = bounds
    pool.emitting = was_emitting
    pool.visible = was_visible
    camera.global_transform = camera_pose
    wall.free()
    lamp.free()
    print("VFX_VOLUME full=",full," partial=",partial," blocked=",blocked," illuminated=",illuminated)
    return art_ok and full>1 and partial>0 and partial<full and absf(blocked)<full*.08 and illuminated>full*1.05 and core.r>.65 and warm_edges>12

# Exercise the same asphalt material and projected headlight rig used in a race.
# A specular-only A/B distinguishes the road highlight from the diffuse light pool.
func road_reflection_test(world: Node3D) -> bool:
    var road_material: ShaderMaterial
    for node in world.find_children("*", "MeshInstance3D", true, false):
        if not node.mesh or not node.mesh.get_surface_count(): continue
        var mat = node.mesh.surface_get_material(0)
        if mat is ShaderMaterial and mat.get_shader_parameter("ground_layers") != null and mat.shader.code.contains("uniform sampler2D ground_layers"):
            road_material = mat
            break
    if not road_material: return false
    var camera_pose := camera.global_transform
    var road := MeshInstance3D.new()
    var surface := BoxMesh.new()
    surface.size = Vector3(22,.12,24)
    road.mesh = surface
    road.material_override = road_material
    root.add_child(road)
    road.global_position = Vector3(0,200,-5)
    camera.global_position = Vector3(0,201.7,-13)
    camera.look_at(Vector3(0,200,-4))
    var head := MeshInstance3D.new()
    head.mesh = QuadMesh.new()
    head.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
    root.add_child(head)
    head.global_position = Vector3(-2,201,1)
    weather.add_emitter(head)
    var controls := {"Headlight projection":true,"Sun glare":false,"Sun shafts":false,
        "Atmospheric scattering":false,"Directional sunlight":false,"Enhanced coronas":false}
    var before: Dictionary = host.classic_graphics_debug({})
    host.classic_graphics_debug(controls)
    await wait_draw(14)
    var spot: SpotLight3D
    for light in weather.spots:
        if light.visible and light.global_position.distance_to(head.global_position)<1:
            spot = light
            break
    if not spot: return false
    var on := root.get_texture().get_image()
    var source_specular := spot.light_specular
    spot.light_specular = 0
    await wait_draw(10)
    var diffuse := root.get_texture().get_image()
    spot.light_specular = source_specular
    head.position.x += 5
    await wait_draw(10)
    var moved := root.get_texture().get_image()
    if not out.is_empty():
        on.save_png(out.path_join("road-left.png"))
        moved.save_png(out.path_join("road-right.png"))
    var specular := 0.0
    var movement := 0.0
    var count := 0
    for y in range(on.get_height()/2,on.get_height()*4/5,2):
        for x in range(on.get_width()/4,on.get_width()*3/4,2):
            var l := on.get_pixel(x,y).get_luminance()
            specular += maxf(0,l-diffuse.get_pixel(x,y).get_luminance())
            movement += absf(l-moved.get_pixel(x,y).get_luminance())
            count += 1
    var followed := spot.global_position.distance_to(head.global_position)<1
    weather.remove_emitter(head)
    head.free()
    await wait_draw(8)
    var unlit := root.get_texture().get_image()
    var reserved: Array = weather.fire.duplicate()
    if reserved.is_empty() or reserved.size() < weather.options.fire_budget: return false
    var positions := PackedVector4Array()
    var ranges := PackedFloat32Array()
    for i in weather.options.fire_budget:
        positions.append(Vector4(i,201,-5,8))
        ranges.append(8.0)
    for hit in 2:
        weather.set_fire(positions,ranges)
        if weather.fire != reserved or not reserved[ranges.size()-1].visible: return false
        weather.set_fire(PackedVector4Array(),PackedFloat32Array())
        if weather.fire != reserved or reserved[0].visible: return false
    weather.set_fire(PackedVector4Array([Vector4(0,201,-5,8)]),PackedFloat32Array([8.0]))
    await wait_draw(8)
    var flash := root.get_texture().get_image()
    var bounce := 0.0
    for y in range(on.get_height()/2,on.get_height()*4/5,3):
        for x in range(on.get_width()/4,on.get_width()*3/4,3):
            bounce+=maxf(0,flash.get_pixel(x,y).r-unlit.get_pixel(x,y).r)
    if not out.is_empty(): flash.save_png(out.path_join("combat-road.png"))
    weather.set_fire(PackedVector4Array(),PackedFloat32Array())
    road.free()
    camera.global_transform = camera_pose
    var restore := {}
    for key in controls:
        if before.has(key): restore[key] = before[key]
    host.classic_graphics_debug(restore)
    print("VFX_ROAD mean_specular=",specular/count," moved=",movement/count," followed=",followed)
    print("VFX_COMBAT_ROAD red_delta=",bounce)
    return followed and specular/count>0.00015 and movement/count>0.001 and bounce>1.0

func visibility_test() -> bool:
    # Inspect actual native ShaderMaterial pixels with an isolated source and depth blocker.
    camera.global_position = Vector3(0,180,0)
    camera.look_at(camera.global_position+Vector3.FORWARD)
    var source := MeshInstance3D.new()
    source.mesh = QuadMesh.new()
    root.add_child(source)
    source.global_position = camera.global_position + Vector3(2.1,-1.2,-12)
    source.look_at(camera.global_position)
    weather.add_emitter(source)
    await wait_draw(30)
    var replaced: bool = source.material_override == weather.hidden_source
    var pixel := camera.unproject_position(source.global_position)
    var opened_image := root.get_texture().get_image()
    var opened: float = opened_image.get_pixel(int(pixel.x),int(pixel.y)).r
    var blocker := MeshInstance3D.new()
    blocker.mesh = BoxMesh.new()
    var black := StandardMaterial3D.new()
    black.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    black.albedo_color = Color.BLACK
    blocker.material_override = black
    root.add_child(blocker)
    blocker.global_position = camera.global_position.lerp(source.global_position,0.66)
    await wait_draw(8)
    var blocked_image := root.get_texture().get_image()
    var blocked: float = blocked_image.get_pixel(int(pixel.x),int(pixel.y)).r
    weather.remove_emitter(source)
    var restored: bool = source.material_override == null
    source.free()
    blocker.free()
    print("VFX_VISIBILITY open=",opened," blocked=",blocked)
    return replaced and restored and opened>.02 and blocked<opened*.1

func capture_boost(world: Node3D) -> bool:
    for tick in 1800:
        if not host.competition_test_step(1.0/60.0,false): return false
    var prior: int = host.get_competition_state().nitrous_ammunition
    if not host.competition_weapon_test_step(1.0/60.0,-1,true): return false
    if host.get_competition_state().nitrous_ammunition != prior-1: return false
    for tick in 20:
        if not host.competition_test_step(1.0/60.0,true): return false
    var boost: GPUParticles3D
    var away := Vector3.ZERO
    var plume := Vector3.ZERO
    var count := 0
    for node in world.find_children("*","GPUParticles3D",true,false):
        if not node.visible or not node.material_override: continue
        var proc: RID = node.process_material.get_rid()
        var data = RenderingServer.material_get_param(proc,"slot_data")
        var positions = RenderingServer.material_get_param(proc,"slot_position")
        if not data is PackedVector4Array: continue
        for i in data.size():
            if int(data[i].w)==8 and data[i].x>0:
                boost=node
                var yaw: float = positions[i].w
                var pitch: float = data[i].z
                away=Vector3(sin(yaw)*cos(pitch),sin(pitch),cos(yaw)*cos(pitch))
                plume=Vector3(positions[i].x,positions[i].y,positions[i].z)
                count+=1
        if boost: break
    if count!=1: return false
    camera.global_position=plume+away*3.0+away.cross(Vector3.UP)*4.4+Vector3.UP*1.6
    camera.look_at(plume+away*.48+Vector3.UP*.20)
    boost.hide()
    await wait_draw(10)
    var base := root.get_texture().get_image()
    boost.show()
    await wait_draw(10)
    var result := root.get_texture().get_image()
    var blue_pixels := 0
    var cyan_pixels := 0
    for y in range(0,result.get_height(),2):
        for x in range(0,result.get_width(),2):
            var colour := result.get_pixel(x,y)
            var diff := colour-base.get_pixel(x,y)
            if diff.b > .10 and diff.b>diff.r+.07:
                if colour.b>colour.g+.13: blue_pixels+=1
                elif colour.g>colour.r+.15: cyan_pixels+=1
    if not out.is_empty(): result.save_png(out.path_join("race-boost.png"))
    print("VFX_BOOST live jets=",count," blue samples=",blue_pixels," cyan samples=",cyan_pixels)
    for tick in 420:
        if not host.competition_test_step(1.0/60.0,false): return false
    var final_slots = RenderingServer.material_get_param(boost.process_material.get_rid(),"slot_data")
    for slot in final_slots:
        if slot.x>0: return false
    return blue_pixels>=10 and cyan_pixels>=5

# Exercise the live HoodPoint and the renderer upload, including the transition to soot.
func capture_engine_fire(world: Node3D) -> bool:
    if not host.set_test_vehicle_damage(.96): return false
    for tick in 40:
        if not host.competition_test_step(1.0/60.0,false): return false
    var fire: GPUParticles3D
    var soot_count := 0
    var center := Vector3.ZERO
    var count := 0
    for node in world.find_children("*","GPUParticles3D",true,false):
        var process: RID = node.process_material.get_rid()
        var slots = RenderingServer.material_get_param(process,"slot_data")
        if not slots is PackedVector4Array: continue
        var positions = RenderingServer.material_get_param(process,"slot_position")
        for i in slots.size():
            if slots[i].x > 0 and int(slots[i].w)==18:
                soot_count+=1
            if slots[i].x > 0 and int(slots[i].w)==16:
                fire=node
                center+=Vector3(positions[i].x,positions[i].y,positions[i].z)
                count+=1
    if count < 2 or soot_count <= count:
        push_error("Expected overlapping flames followed by soot, found %d and %d" % [count,soot_count])
        return false
    center/=count
    camera.global_position=center+Vector3(5.5,1.2,2.0)
    camera.look_at(center+Vector3.UP*.25)
    host.sync_preview_camera_lights()
    var native_soot := world.find_children("SmokeFog_*","FogVolume",true,false)
    if not native_soot.is_empty():
        var visible_soot := 0
        for puff in native_soot:
            if puff.is_visible_in_tree(): visible_soot += 1
        var fog_environment: Environment = world.get_node("Environment").environment
        if visible_soot == 0 or not fog_environment.volumetric_fog_enabled:
            push_error("Native engine soot did not activate the shared fog grid")
            return false
        print("NATIVE_ENGINE_SOOT visible=",visible_soot)
    fire.hide()
    await wait_draw(10)
    var baseline := root.get_texture().get_image()
    fire.show()
    await wait_draw(10)
    var result := root.get_texture().get_image()
    var warm := 0
    var clipped := 0
    for y in range(0,result.get_height(),2):
        for x in range(0,result.get_width(),2):
            var lit := result.get_pixel(x,y)
            if lit.r-baseline.get_pixel(x,y).r > .08:
                if lit.r > lit.b+.16: warm+=1
                if minf(lit.g,lit.b)>.94: clipped+=1
    if not out.is_empty(): result.save_png(out.path_join("engine-fire.png"))
    print("VFX_ENGINE_FIRE hot puffs=",count," warm samples=",warm," clipped samples=",clipped)
    if not host.set_test_vehicle_damage(0): return false
    for tick in 90:
        if not host.competition_test_step(1.0/60.0,false): return false
    var drained = RenderingServer.material_get_param(fire.process_material.get_rid(),"slot_data")
    for slot in drained:
        if slot.x>0: return false
    return warm>10 and clipped<warm*.15

func run():
    if "--vfx-profile" not in OS.get_cmdline_user_args():
        push_error("The visibility readback fixture requires --vfx-profile")
        quit(1)
        return
    for arg in OS.get_cmdline_user_args():
        if arg.begins_with("--capture-output="): out = arg.trim_prefix("--capture-output=")
    if not out.is_empty(): DirAccess.make_dir_recursive_absolute(out)
    host = ClassDB.instantiate("GameHost")
    root.add_child(host)
    host.set_process(false)
    host.set_process_input(false)
    host.graphics_test_apply({"pipeline":1,"preset":1},false)
    host.restart_smoke_scene()
    host.set_camera_view_for_test(1)
    for i in range(80): host.competition_test_step(.1,true)
    var world: Node3D = host.get_node("Presentation")
    for prefix in ["GuideLamp","TrackLight","TrackCorona"]:
        if not world.find_children(prefix+"*","",true,false).is_empty():
            push_error("Unexpected supplemental track source: "+prefix)
            quit(1)
            return
    camera = world.get_node("Camera")
    weather = world.get_node("WeatherLights")
    if RenderingServer.get_current_rendering_method()=="forward_plus" and weather.options.mist_density > 0:
        var mist = weather.get_node_or_null("TrackGroundMist")
        if not mist or not mist.visible or mist.material.get_shader_parameter("density") <= 0.0 or not is_equal_approx(
                mist.material.get_shader_parameter("bank_depth"), host.classic_graphics_debug({}).mist_depth):
            push_error("Track ground mist was not configured")
            quit(1)
            return
    viewport = root.get_viewport_rid()
    RenderingServer.viewport_set_measure_render_time(viewport,true)
    var race_camera := camera.global_transform
    if "--engine-fire-only" in OS.get_cmdline_user_args():
        var ok := await capture_engine_fire(world)
        root.remove_child(host)
        host.free()
        await wait_draw(8)
        if ok: print("ROADWARS_VFX_OK")
        quit(0 if ok else 1)
        return
    if "--boost-only" in OS.get_cmdline_user_args():
        var ok := await capture_boost(world)
        root.remove_child(host)
        host.free()
        await wait_draw(8)
        if ok: print("ROADWARS_VFX_OK")
        quit(0 if ok else 1)
        return
    if "--volume-only" in OS.get_cmdline_user_args():
        for tick in 540: host.drive_test_step(1.0/60.0,0,1,0,false)
        var ok := await volume_intersection_test()
        if ok: ok = await road_reflection_test(world)
        root.remove_child(host)
        host.free()
        await wait_draw(8)
        if ok: print("ROADWARS_VFX_OK")
        quit(0 if ok else 1)
        return
    var found := false
    for i in range(1200):
        if not host.drive_test_step(1.0/60.0,1.0 if i>=240 and i<420 else 0.0,1,0,false,i>=260 and i<380): break
        if i>=285 and host.get_tire_particle_count() >= 8:
            found = true
            break
    if not found:
        push_error("No original particle emission during fixture")
        quit(1)
        return
    print("VFX_PARTICLES tire_slots=",host.get_tire_particle_count())
    if not await capture_skid(world):
        push_error("Live tire smoke draw missing")
        quit(1)
        return
    await phase("01-particles",{"Soft particles":true,"Particle lighting":true})
    if not await volume_intersection_test():
        push_error("Volumetric extinction, scene depth or local scattering failed")
        quit(1)
        return
    if not await road_reflection_test(world):
        push_error("Road specular or headlamp tracking failed")
        quit(1)
        return
    var headlights := world.find_children("HeadlampCorona*","MeshInstance3D",true,false)
    if headlights.is_empty():
        push_error("Original headlamp attachments missing")
        quit(1)
        return
    var lamp: MeshInstance3D = headlights[0]
    var front := -lamp.global_basis.z.normalized()
    # The player's front equipment can mask both lamp centres straight ahead.
    camera.global_position = lamp.global_position + front*7 - lamp.global_basis.x.normalized()*3.85 + Vector3.UP*1.5
    camera.look_at(lamp.global_position)
    await phase("02-lamps",{"Enhanced coronas":true,"Headlight projection":true})
    if not await visibility_test():
        push_error("Native depth-aware corona occlusion failed")
        quit(1)
        return
    camera.global_position = Vector3(0,180,0)
    camera.look_at(camera.global_position + world.get_node("Sun").global_basis.z)
    await phase("03-sun",{"Sun glare":true,"Lens flare":true})
    camera.global_position = race_camera.origin
    camera.look_at(camera.global_position-race_camera.basis.z+Vector3.UP*.19)
    await phase("04-clouds",{"Procedural clouds":true})
    camera.global_transform = race_camera
    await phase("05-shadows-shafts",{"Cloud shadows":true,"Sun shafts":true})
    await phase("06-composition",{"Enhanced VFX":true})
    root.remove_child(host)
    host.free()
    await wait_draw(8)
    print("ROADWARS_VFX_OK")
    quit()
