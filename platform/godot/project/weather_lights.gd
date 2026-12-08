extends Node3D

const CoronaShader := preload("res://corona.gdshader")
var camera: Camera3D
var sun: DirectionalLight3D
var overlay: MeshInstance3D
var material := ShaderMaterial.new()
var hidden_source := StandardMaterial3D.new()
var billboard := QuadMesh.new()
var emitters := {}
var spots: Array[SpotLight3D] = []
var fire: Array[OmniLight3D] = []
var mist: FogVolume
var mist_material := ShaderMaterial.new()
var options := {}
var active := false
var forward_plus := RenderingServer.get_current_rendering_method() == "forward_plus"
var garage := false

func configure_garage():
    garage=true
    configure({"active":true,"Enhanced coronas":true,"Headlight projection":true,
        "Particle lighting":false,"corona_energy":.9,"corona_angle":.002,
        "corona_range":70.0,"fog_density":0.0,"fire_energy":0.0,"fire_budget":0,
        "mist_density":0.0,"beam_density":0.0,"budget":4,"headlight_energy":1.3},null,null)

func _exit_tree():
    for mesh in emitters.keys():
        if is_instance_valid(mesh): remove_emitter(mesh)

func _retire_emitter(mesh: MeshInstance3D):
    if emitters.has(mesh): remove_emitter(mesh)

func initialize(view: Camera3D):
    camera = view
    hidden_source.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
    hidden_source.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    hidden_source.albedo_color = Color(0,0,0,0)
    material.shader = CoronaShader
    billboard.material = material
    process_priority = 90
    set_process(false)
    if not forward_plus: return
    var layer := Shader.new()
    layer.code = """shader_type fog;
global uniform bool trackview_clock;
global uniform float trackview_seconds;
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
    DENSITY = 0.0;
    ALBEDO = mist_colour;
    // Empty froxels above the bank need no noise or cover-map fetches.
    if (density > 0.0 && p.y < base_height + bank_depth) {
        vec2 drift = vec2(0.16,0.08)*(trackview_clock ? trackview_seconds : TIME);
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
    }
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
    if not mesh.tree_exiting.is_connected(_retire_emitter.bind(mesh)):
        mesh.tree_exiting.connect(_retire_emitter.bind(mesh),CONNECT_ONE_SHOT)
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
        sprite.layers=4
        sprite.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
        sprite.position = box.get_center()
        sprite.extra_cull_margin = 3
        mesh.add_child(sprite)
        var radius := clampf(maxf(box.size.x,box.size.y)*.65,.09,.36)
        var vehicle_lamp := not mesh.is_in_group("underground_train_headlamps")
        sprite.set_instance_shader_parameter("world_radius",radius*(1.25 if vehicle_lamp else 1.0))
        sprite.set_instance_shader_parameter("headlight_brightness",2.0 if vehicle_lamp else 1.0)
        sprite.set_meta("headlight_energy_scale",mesh.get_meta("headlight_energy_scale",1.0))
        sprite.hide()
        entry.sprites.append({"node":sprite})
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
        e.node.free()
    _replace_source(mesh,false)
    emitters.erase(mesh)

func disable():
    active = false
    set_process(false)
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
    set_process(true)
    material.set_shader_parameter("fog_density",settings.fog_density)
    material.set_shader_parameter("intensity",settings.corona_energy)
    material.set_shader_parameter("angular_radius",settings.corona_angle)
    material.set_shader_parameter("max_distance",settings.corona_range)
    material.set_shader_parameter("light_colour",Vector3(1.0,.94,.85) if garage else Vector3(.88,.94,1.0))
    for mesh in emitters:
        _build_sprites(mesh)
        _replace_source(mesh,settings["Enhanced coronas"])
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
    while fire.size() < settings.fire_budget:
        var lamp := OmniLight3D.new()
        lamp.name = "CombatLight"
        lamp.light_volumetric_fog_energy = .8
        lamp.shadow_enabled = fire.size() < 2
        lamp.hide()
        add_child(lamp)
        fire.append(lamp)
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
        # Clear tracks still scatter headlights through emitted smoke. The grid
        # has zero global density, so a lamp never creates an independent beam.
        spot.light_volumetric_fog_energy = (20.0 * settings.beam_density if settings.mist_density > 0
            else 1.0 if settings.get("froxel_smoke",false) else 0.0)
    _process(1.0/60.0)

func _process(delta: float):
    if not active: return
    if garage:
        var room := get_parent().get_parent()
        for mesh in get_tree().get_nodes_in_group("garage_headlamp_sources"):
            if room.is_ancestor_of(mesh): add_emitter(mesh)
    var eye := camera.global_position
    if mist and mist.visible:
        mist.global_position = Vector3(eye.x,options.mist_height,eye.z)
    var candidates: Array = []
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
            sprite.visible = corona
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
            if not garage: spot.light_color=Color(.91,.95,1.0)
            spot.light_energy = options.headlight_energy*sprite.get_meta("headlight_energy_scale",1.0)*(1.0-smoothstep(30,50,sqrt(candidates[i][0])))

func set_fire(lights: PackedVector4Array, ranges: PackedFloat32Array, colours := PackedColorArray()):
    for i in fire.size():
        var lamp := fire[i]
        lamp.visible = active and i<lights.size()
        if lamp.visible:
            var p := lights[i]
            lamp.global_position = Vector3(p.x,p.y,p.z)
            lamp.light_energy = p.w
            lamp.omni_range = ranges[i]
            lamp.light_color = colours[i] if i < colours.size() else Color(1.0,.57,.22)
