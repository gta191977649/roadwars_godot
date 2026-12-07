extends Node3D

const FixtureMounts := preload("res://garage_room/fixture_mounts.gd")
const WorkshopDust := preload("res://garage_room/dust.gd")

# All garage and store illumination lives under this rig, including the light
# sources attached to the original room fixture positions.
var fixtures: Array[SpotLight3D] = []
var stand_lights: Array[SpotLight3D] = []

func add_lamp(point: Vector3, direction: Vector3, colour: Color, energy: float,
        reach: float, is_fixture: bool, shadows: bool) -> void:
    var lamp := SpotLight3D.new()
    lamp.name = "Fixture" if is_fixture else "StandLight"
    add_child(lamp,true)
    lamp.position = point
    lamp.look_at(point+direction,Vector3.RIGHT if absf(direction.y)>.98 else Vector3.UP)
    lamp.light_color = colour
    lamp.light_energy = energy
    lamp.spot_range = reach
    lamp.spot_angle = 38.0 if is_fixture else 72.0
    lamp.spot_angle_attenuation = 1.25
    lamp.shadow_enabled = shadows
    lamp.shadow_bias = .035
    if not is_fixture:
        stand_lights.append(lamp)
    if is_fixture:
        fixtures.append(lamp)
        # The luminous lens has a fixed physical extent. The haze outside it is
        # produced by light scattering, so the lens stays small even head on.
        var lens := MeshInstance3D.new()
        lens.name = "Lens"
        var shape := SphereMesh.new()
        shape.radius = .035
        shape.height = .070
        shape.radial_segments = 16
        shape.rings = 7
        lens.mesh = shape
        var face := StandardMaterial3D.new()
        face.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
        face.albedo_color = colour
        lens.material_override = face
        lens.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
        lamp.add_child(lens)
        # Separate a painted cast housing, exposed steel rim and luminous glass.
        # These modern fixture details follow the existing authored light anchor.
        var housing := MeshInstance3D.new()
        housing.name = "LampHousing"
        var body := CylinderMesh.new()
        body.top_radius = .067
        body.bottom_radius = .076
        body.height = .11
        body.radial_segments = 20
        housing.mesh = body
        housing.rotation.x = PI*.5
        housing.position.z = .065
        var coating := StandardMaterial3D.new()
        coating.albedo_color = Color(.13,.145,.16)
        coating.roughness = .76
        housing.material_override = coating
        housing.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
        lamp.add_child(housing)
        var rim := MeshInstance3D.new()
        rim.name = "LampSteelRim"
        # An annular face avoids a solid cap hiding the lens.
        var vertices := PackedVector3Array()
        var indices := PackedInt32Array()
        var normals := PackedVector3Array()
        for i in 25:
            var angle := TAU*float(i)/24.0
            for radius in [.039,.067]:
                vertices.append(Vector3(cos(angle)*radius,sin(angle)*radius,-.018))
                normals.append(Vector3(0,0,-1))
            if i < 24:
                var a := i*2
                indices.append_array(PackedInt32Array([a,a+2,a+1,a+1,a+2,a+3]))
        var arrays := []
        arrays.resize(Mesh.ARRAY_MAX)
        arrays[Mesh.ARRAY_VERTEX] = vertices
        arrays[Mesh.ARRAY_NORMAL] = normals
        arrays[Mesh.ARRAY_INDEX] = indices
        var ring := ArrayMesh.new()
        ring.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,arrays)
        rim.mesh = ring
        var steel := StandardMaterial3D.new()
        steel.albedo_color = Color(.56,.59,.62)
        steel.metallic = .94
        steel.roughness = .43
        steel.cull_mode = BaseMaterial3D.CULL_DISABLED
        rim.material_override = steel
        rim.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
        lamp.add_child(rim)

func finish_room(focus: Vector3, vehicle_stand: bool, ray_shader: Shader, camera: Camera3D, ray_quality: int) -> void:
    if not vehicle_stand:
        # Layer two follows the displayed part through purchases and rotation.
        for lamp in stand_lights:
            lamp.light_cull_mask = 2
            lamp.look_at(focus)
            lamp.light_energy *= 1.8
        # A small pool inside the opening separates dark handles and trim
        # from the backplate. Its range ends inside the display cabinet.
        var recess := OmniLight3D.new()
        recess.name = "DisplayLamp"
        add_child(recess)
        recess.position = focus + Vector3(.12,.32,-.30)
        recess.omni_range = 1.05
        recess.omni_attenuation = 1.0
        recess.light_color = Color(1.,.94,.85)
        recess.light_energy = 1.15
        for lamp in fixtures:
            lamp.light_energy *= .35
    if vehicle_stand and stand_lights.size() == 3:
        # Keep a pool under the car from the key. Fill and rim affect bodywork,
        # glass and wheels only, even while the vehicle turns or is replaced.
        var key := stand_lights[0]
        key.spot_angle = 43.
        key.light_color = Color(1.,.90,.78)
        key.light_energy = 8.4
        var fill := stand_lights[1]
        fill.light_cull_mask = 2
        fill.light_energy = 2.8
        fill.light_color = Color(1.,.88,.73)
        var rim := stand_lights[2]
        rim.light_cull_mask = 2
        rim.spot_angle = 48.
        rim.light_energy = 4.6
        rim.light_color = Color(1.,.81,.62)
        for lamp in fixtures:
            lamp.light_energy *= .55
            lamp.light_color = Color(1.,.83,.64)
    if vehicle_stand:
        var headlights := preload("res://weather_lights.gd").new()
        headlights.name="VehicleHeadlights"
        add_child(headlights)
        headlights.initialize(camera)
        headlights.configure_garage()
        var roof: Node = null
        for part in get_parent().find_children("*","Node3D",true,false):
            if String(part.name).to_lower() == "roof":
                roof = part
                break
        if roof:
            var sections := roof.find_children("*","MeshInstance3D",false,false)
            if not sections.is_empty():
                var skylight = preload("res://garage_room/skylight.gd").new()
                skylight.name = "Skylight"
                add_child(skylight)
                skylight.illuminate(sections[0],focus,ray_shader,camera,ray_quality)
    # Original halo anchors mark light sources, not mechanical mounting points.
    # Connect each housing to an actual opaque room triangle before displaying it.
    var mount_surfaces := FixtureMounts.surfaces(get_parent())
    for lamp in fixtures:
        if not FixtureMounts.attach(lamp,mount_surfaces,focus+Vector3.UP*.3):
            push_warning("Room fixture has no opaque mounting surface within reach")
            for child in lamp.get_children():
                if child is MeshInstance3D: child.hide()
    if vehicle_stand and not stand_lights.is_empty():
        var dust := WorkshopDust.new()
        dust.name = "WorkshopDust"
        add_child(dust)
        dust.initialize(focus,stand_lights[0])
    var bounds := AABB(focus-Vector3(5,1,5),Vector3(10,5,10))
    for lamp in fixtures:
        bounds = bounds.expand(lamp.position)
    bounds = bounds.grow(.7)
    var probe := ReflectionProbe.new()
    probe.name = "RoomReflection"
    probe.position = bounds.get_center()
    probe.size = bounds.size
    probe.box_projection = true
    probe.interior = true
    probe.ambient_mode = ReflectionProbe.AMBIENT_COLOR
    probe.ambient_color = Color(.61,.55,.46) if vehicle_stand else Color(.50,.55,.65)
    probe.ambient_color_energy = .65
    probe.enable_shadows = true
    probe.update_mode = ReflectionProbe.UPDATE_ALWAYS
    probe.intensity = .65
    add_child(probe)
    probe.cull_mask = 3
    for lamp in fixtures:
        if not lamp.has_meta("mount_contact"): continue
        var scatter := MeshInstance3D.new()
        scatter.name = "ScatteredLight"
        # A bounded volume centred on the lens. This layer is camera-visible
        # and excluded from the reflection probe's six secondary views.
        scatter.layers = 4
        var radius := .45
        var box := BoxMesh.new()
        box.size = Vector3.ONE*2.*radius
        scatter.mesh = box
        var material := ShaderMaterial.new()
        material.shader = preload("res://garage_room/scattering.gdshader")
        material.set_shader_parameter("radius",radius)
        scatter.material_override = material
        scatter.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
        lamp.add_child(scatter)
    set_process(not fixtures.is_empty())

func _process(_delta: float) -> void:
    for lamp in fixtures:
        var lens: MeshInstance3D = lamp.get_node("Lens")
        lens.visible = lamp.light_energy > .001 and lamp.has_meta("mount_contact")
        var face: StandardMaterial3D = lens.material_override
        face.albedo_color = lamp.light_color
        var beam := lamp.get_node_or_null("ScatteredLight") as MeshInstance3D
        if beam:
            var mat: ShaderMaterial = beam.material_override
            mat.set_shader_parameter("source_colour",lamp.light_color)
            mat.set_shader_parameter("source_energy",lamp.light_energy)

func set_ray_quality(quality: int) -> void:
    var skylight := get_node_or_null("Skylight")
    if skylight: skylight.set_ray_quality(quality)
