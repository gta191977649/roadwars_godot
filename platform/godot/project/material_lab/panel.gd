extends Node
# Material preview and edit policy only. All diagnostic widgets live in the ImGui adapter.
var lab
var host
var previous_state: Dictionary
var ids: Array
var selected: String
var values: Dictionary
var light := DirectionalLight3D.new()
var ball := MeshInstance3D.new()
var plane := MeshInstance3D.new()
var rotate_light := true

func setup(controller):
    lab = controller
    host = lab.get_parent()
    while host and not host.has_method("classic_graphics_debug"): host = host.get_parent()
    previous_state = host.classic_graphics_debug({})
    ids = lab.surfaces.keys()
    ids.sort()
    make_preview()
    if ids.is_empty(): return
    var first = ids[0]
    for id in ids:
        if lab.manifest.has_section_key("surfaces",id):
            first = id
            break
    select_surface(first)

func debug_state() -> Dictionary:
    return {"ids":ids,"selected":selected,"values":values,"types":lab.TYPES,
        "modes":lab.MODES,"dry":values.get("kind","") in lab.DRY,
        "rotate":rotate_light,"message":lab.message,
        "preview":ball.get_viewport().get_texture()}

func edit_value(key: String, value: Variant):
    values[key] = value
    apply()

func change_type(kind: String):
    var mode = values.source
    values = lab.defaults(kind)
    values.source = mode
    apply()

func change_source(mode: String):
    values.source = mode
    host.classic_graphics_debug({"enhanced":mode!="Original","view":1 if mode=="Original" else 0})
    apply()

func select_surface(id: String):
    selected = id
    values = lab.settings(id)
    if values.source == "Disabled": values.source = "Flat"
    change_source(values.source)

func save_profile():
    lab.approve(selected,values)

func import_normal_path(path: String):
    if not lab.normal_asset(path):
        lab.message = "Cannot read normal PNG."
    elif values.source == "Archived":
        var dest: String = lab.asset_path(selected,values)
        if DirAccess.make_dir_recursive_absolute(dest.get_base_dir()) == OK and DirAccess.copy_absolute(path,dest) == OK:
            lab.textures.erase(dest)
            apply()
        else:
            lab.message = "Could not install the archived reference."
    else:
        values.authored_file = path
        change_source("Authored")

func make_preview():
    var viewport := SubViewport.new()
    viewport.world_3d = World3D.new()
    viewport.size = Vector2i(620,200)
    add_child(viewport)
    var env := Environment.new()
    env.background_mode = Environment.BG_COLOR
    env.background_color = Color(.13,.14,.16)
    env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
    env.ambient_light_color = Color(.65,.67,.7)
    env.ambient_light_energy = .55
    viewport.world_3d.environment = env
    var camera := Camera3D.new()
    viewport.add_child(camera)
    camera.position = Vector3(0,1.6,3.4)
    camera.look_at(Vector3(0,.25,0))
    camera.fov = 36
    var mesh := SphereMesh.new()
    ball.mesh = mesh
    viewport.add_child(ball)
    ball.position = Vector3(-.85,.52,0)
    var ground := PlaneMesh.new()
    ground.size = Vector2(2.3,1.55)
    plane.mesh = ground
    viewport.add_child(plane)
    plane.position.x = .65
    viewport.add_child(light)
    light.rotation_degrees = Vector3(-36,-35,0)
    light.light_energy = 1.25

func apply():
    lab.apply(selected,values)
    var actual: ShaderMaterial = lab.selected_material(selected)
    if not actual: return
    var material: ShaderMaterial = actual.duplicate()
    # The preview has its own light, sky and geometry; exclude world-space course data.
    for key in ["has_cover","interior_lit"]:
        material.set_shader_parameter(key,false)
    material.set_shader_parameter("cloud_shadow_strength",0.)
    material.set_shader_parameter("ground_course_bounds",Vector4.ZERO)
    material.set_shader_parameter("ground_finish",Vector3(.78,.88,0))
    plane.material_override = material
    var sphere_mat: ShaderMaterial = material.duplicate()
    sphere_mat.set_shader_parameter("relief_planar",false)
    ball.material_override = sphere_mat

func _process(delta):
    if rotate_light and light.is_inside_tree(): light.rotation.y += delta*.50

func close():
    if host and not previous_state.is_empty():
        host.classic_graphics_debug({"enhanced":previous_state.enhanced,"view":previous_state.view})
    lab.close_lab()
