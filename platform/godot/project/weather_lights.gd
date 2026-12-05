extends Node3D

const VisibilityPass := preload("res://light_visibility.gd")
const CoronaShader := preload("res://corona.gdshader")
var camera: Camera3D
var sun: DirectionalLight3D
var overlay: MeshInstance3D
var history: VisibilityPass
var compositor: Compositor
var material := ShaderMaterial.new()
var hidden_source := StandardMaterial3D.new()
var billboard := QuadMesh.new()
var emitters := {}
var available: Array[int] = []
var spots: Array[SpotLight3D] = []
var fire: Array[OmniLight3D] = []
var mist: FogVolume
var mist_material := ShaderMaterial.new()
var samples := PackedFloat32Array()
var options := {}
var active := false
var forward_plus := RenderingServer.get_current_rendering_method() == "forward_plus"

func initialize(view: Camera3D):
    camera = view
    hidden_source.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
    hidden_source.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    hidden_source.albedo_color = Color(0,0,0,0)
    material.shader = CoronaShader
    billboard.material = material
    samples.resize(VisibilityPass.SLOTS*4)
    for i in range(VisibilityPass.SLOTS-1,0,-1): available.append(i)
    process_priority = 90
    set_process(false)
    if not forward_plus: return
    var layer := Shader.new()
    layer.code = """shader_type fog;
uniform sampler2D noise_map : filter_linear, repeat_enable;
uniform sampler2D cover_map : filter_nearest, repeat_disable;
uniform vec4 cover_bounds;
uniform bool has_cover;
uniform float density;
uniform float base_height;
uniform float bank_depth;
uniform vec3 mist_colour : source_color;
void fog() {
    vec3 p = WORLD_POSITION;
    vec2 drift = vec2(0.16,0.08)*TIME;
    vec2 field = (p.xz-drift+vec2(0.3,-0.2)*p.y)/256.0;
    float bank = textureLod(noise_map,field*0.085,0.0).r;
    float detail = textureLod(noise_map,field*0.24+0.39,0.0).r;
    float top = base_height + bank_depth * mix(.35,1.0,bank);
    float height = 1.0-smoothstep(base_height,top,p.y);
    float air = 1.0;
    vec2 uv = (p.xz-cover_bounds.xy)*cover_bounds.zw;
    if (has_cover && all(greaterThanEqual(uv,vec2(0.0))) && all(lessThan(uv,vec2(1.0)))) {
        vec3 span = textureLod(cover_map,uv,0.0).rgb;
        air -= span.b*smoothstep(span.r-1.5,span.r-.1,p.y)*(1.0-smoothstep(span.g-.35,span.g+.05,p.y));
    }
    float edge = smoothstep(0.0,3.0,-SDF);
    DENSITY = density*height*air*edge*smoothstep(0.23,0.81,bank*0.75+detail*0.25);
    ALBEDO = mist_colour;
}"""
    mist_material.shader = layer

func set_mist_cover(texture, bounds: Vector4):
    if not forward_plus: return
    mist_material.set_shader_parameter("has_cover",texture != null)
    mist_material.set_shader_parameter("cover_map",texture)
    mist_material.set_shader_parameter("cover_bounds",bounds)

func add_emitter(mesh: MeshInstance3D):
    if emitters.has(mesh): return
    emitters[mesh] = {"original_material":mesh.material_override, "sprites":[]}
    if active: _build_sprites(mesh)

func _build_sprites(mesh: MeshInstance3D):
    var entry: Dictionary = emitters[mesh]
    if not entry.sprites.is_empty() or not mesh.mesh: return
    var boxes: Array[AABB] = []
    # Each original headlamp is a separate indexed island in the authored lamp mesh.
    var arrays := mesh.mesh.surface_get_arrays(0)
    var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
    var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
    var islands := {}
    for i in range(0,indices.size(),3):
        var group: Array = []
        for j in range(3):
            var index := indices[i+j]
            if islands.has(index): group.append_array(islands[index])
            group.append(index)
        var distinct := {}
        for index in group: distinct[index]=true
        var merged := distinct.keys()
        for index in merged: islands[index]=merged
    var visited := {}
    for i in islands:
        if visited.has(i): continue
        var box := AABB(vertices[i],Vector3.ZERO)
        for index in islands[i]:
            box = box.expand(vertices[index])
            visited[index] = true
        boxes.append(box)
    for box in boxes:
        var sprite := MeshInstance3D.new()
        sprite.name = "HeadlampCorona"
        sprite.mesh = billboard
        sprite.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
        sprite.position = box.get_center()
        sprite.extra_cull_margin = 3
        mesh.add_child(sprite)
        var radius := clampf(maxf(box.size.x,box.size.y)*.65,.09,.36)
        sprite.set_instance_shader_parameter("world_radius",radius)
        sprite.hide()
        entry.sprites.append({"node":sprite,"slot":0})
    _replace_source(mesh,options.get("Enhanced coronas",false))

# The game's custom flare shaders write ALPHA explicitly. Override their draw material
# while the child corona owns the emission, retaining native visibility and attachment transforms.
func _replace_source(mesh: MeshInstance3D, replace: bool):
    if replace and mesh.material_override != hidden_source:
        emitters[mesh].original_material = mesh.material_override
        mesh.material_override = hidden_source
    elif not replace and mesh.material_override == hidden_source:
        mesh.material_override = emitters[mesh].original_material

func mesh_changed(mesh: MeshInstance3D):
    if not emitters.has(mesh): return
    remove_emitter(mesh)
    add_emitter(mesh)

func remove_emitter(mesh: MeshInstance3D):
    if not emitters.has(mesh): return
    for e in emitters[mesh].sprites:
        if e.slot: available.append(e.slot)
        e.node.free()
    _replace_source(mesh,false)
    emitters.erase(mesh)

func disable():
    active = false
    set_process(false)
    if history: history.enabled = false
    if is_instance_valid(overlay):
        overlay.mesh.surface_get_material(0).set_shader_parameter("history_ready",false)
    for mesh in emitters:
        _replace_source(mesh,false)
        for e in emitters[mesh].sprites: e.node.hide()
    for spot in spots: spot.hide()
    for lamp in fire: lamp.hide()
    if mist: mist.hide()

func configure(settings: Dictionary, light: DirectionalLight3D, shaft: MeshInstance3D):
    options = settings
    sun = light
    overlay = shaft
    if not settings.active:
        disable()
        return
    active = true
    if not forward_plus: settings["Enhanced coronas"] = false
    if forward_plus and not history:
        history = VisibilityPass.new()
        compositor = Compositor.new()
        compositor.compositor_effects = [history]
        camera.compositor = compositor
    if history:
        history.profile = settings.timing or "--vfx-profile" in OS.get_cmdline_user_args()
        history.enabled = settings["Enhanced coronas"] or (settings.sun_visible and
            (settings["Sun shafts"] or settings["Sun glare"] or settings["Lens flare"]))
        material.set_shader_parameter("light_history",history.texture)
    set_process(true)
    material.set_shader_parameter("fog_density",settings.fog_density)
    material.set_shader_parameter("intensity",settings.corona_energy)
    material.set_shader_parameter("angular_radius",settings.corona_angle)
    material.set_shader_parameter("max_distance",settings.corona_range)
    for mesh in emitters:
        _build_sprites(mesh)
        _replace_source(mesh,settings["Enhanced coronas"])
    if overlay and history:
        var shaft_material := overlay.mesh.surface_get_material(0) as ShaderMaterial
        shaft_material.set_shader_parameter("light_history",history.texture)
        shaft_material.set_shader_parameter("history_ready",true)
    if not settings["Particle lighting"] or settings.fire_energy<=0:
        for lamp in fire: lamp.hide()
    if forward_plus:
        if settings.mist_density > 0.0 and not mist:
            mist = FogVolume.new()
            mist.name = "TrackGroundMist"
            mist.shape = RenderingServer.FOG_VOLUME_SHAPE_BOX
            mist.material = mist_material
            add_child(mist)
        if mist:
            mist.visible = settings.mist_density > 0.0
            mist.size = Vector3(192,2.0*(settings.mist_depth+16.0),192)
            mist_material.set_shader_parameter("bank_depth",settings.mist_depth)
            mist_material.set_shader_parameter("density",settings.mist_density)
            mist_material.set_shader_parameter("base_height",settings.mist_height)
            mist_material.set_shader_parameter("mist_colour",settings.mist_colour)
            mist_material.set_shader_parameter("noise_map",settings.mist_noise)
    while spots.size() < settings.budget:
        var spot := SpotLight3D.new()
        spot.name = "ProjectedHeadlight"
        spot.spot_range = 34.0
        spot.spot_angle = 25.0
        spot.light_specular = .52
        spot.spot_angle_attenuation = 1.4
        spot.shadow_enabled = true
        add_child(spot)
        spot.hide()
        spots.append(spot)
    for spot in spots:
        spot.light_volumetric_fog_energy = 20.0 * settings.beam_density if settings.mist_density > 0 else 0.0
    _process(1.0/60.0)

func _sample(slot: int, world: Vector3, depth: float, footprint: float):
    var uv := camera.unproject_position(world)/camera.get_viewport().get_visible_rect().size
    var base := slot*4
    samples[base] = uv.x
    samples[base+1] = uv.y
    samples[base+2] = depth
    samples[base+3] = footprint

func _process(delta: float):
    if not active: return
    samples.fill(0)
    var eye := camera.global_position
    if mist and mist.visible:
        mist.global_position = Vector3(eye.x,options.mist_height,eye.z)
    var candidates: Array = []
    if options.sun_visible and overlay and overlay.visible:
        var point := eye + sun.global_basis.z.normalized()*camera.far*.9
        if not camera.is_position_behind(point): _sample(0,point,-1,2.0)
    var limit: float = options.corona_range*options.corona_range
    for mesh in emitters:
        var entry: Dictionary = emitters[mesh]
        _replace_source(mesh,options["Enhanced coronas"])
        var visible: bool = mesh.is_visible_in_tree()
        for e in entry.sprites:
            var sprite: MeshInstance3D = e.node
            var pos := sprite.global_position
            var d := eye.distance_squared_to(pos)
            var corona: bool = visible and options["Enhanced coronas"] and d<limit and camera.is_position_in_frustum(pos)
            if corona and not e.slot and not available.is_empty():
                e.slot = available.pop_back()
                sprite.set_instance_shader_parameter("light_slot",e.slot)
            elif not corona and e.slot:
                available.append(e.slot)
                e.slot = 0
            sprite.visible = corona and e.slot != 0
            if sprite.visible: _sample(e.slot,pos,-camera.to_local(pos).z,1.5)
            if visible and options["Headlight projection"] and d<2500.0:
                candidates.append([d,sprite])
    candidates.sort_custom(func(a,b): return a[0]<b[0])
    for i in range(spots.size()):
        var spot := spots[i]
        spot.visible = i<candidates.size() and i<options.budget
        if spot.visible:
            var sprite: MeshInstance3D = candidates[i][1]
            spot.global_transform = sprite.global_transform.orthonormalized()
            spot.translate_object_local(Vector3(0,0,-0.12))
            spot.rotate_object_local(Vector3.RIGHT,-0.095)
            spot.light_color = Color(1,.93,.84)
            spot.light_energy = options.headlight_energy*(1.0-smoothstep(30,50,sqrt(candidates[i][0])))
    if history and history.enabled: history.submit(samples,camera.near,camera.far,clampf(delta,.001,.1))

func set_fire(lights: PackedVector4Array, ranges: PackedFloat32Array, colours := PackedColorArray()):
    while fire.size() < lights.size():
        var lamp := OmniLight3D.new()
        lamp.name = "CombatLight"
        lamp.light_volumetric_fog_energy = .8
        add_child(lamp)
        fire.append(lamp)
    for i in fire.size():
        var lamp := fire[i]
        lamp.visible = active and i<lights.size()
        if lamp.visible:
            var p := lights[i]
            lamp.shadow_enabled = i < 2
            lamp.global_position = Vector3(p.x,p.y,p.z)
            lamp.light_energy = p.w
            lamp.omni_range = ranges[i]
            lamp.light_color = colours[i] if i < colours.size() else Color(1.0,.57,.22)

func visibility_gpu_ms() -> float:
    return history.last_gpu_ms() if history and active else -1.0

func _exit_tree():
    if is_instance_valid(camera) and camera.compositor == compositor: camera.compositor = null
    if history:
        history.release()
