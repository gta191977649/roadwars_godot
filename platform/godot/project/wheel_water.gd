extends Node3D

const MAX_WAKES := 48
const DROPS := 320
var wheel_history := {}
var wet_faces := {}
var wakes: Array[Vector4] = []
var previous_time := -1.0
var spray: MultiMeshInstance3D
var droplets: MultiMesh
var drop_material: ShaderMaterial
var last_spray := -10.0
var next_drop := 0
var rng := RandomNumberGenerator.new()

func _ready() -> void:
    rng.seed = 4129
    drop_material = ShaderMaterial.new()
    drop_material.shader = preload("res://wheel_spray.gdshader")
    drop_material.render_priority = 3
    var quad := QuadMesh.new()
    quad.size = Vector2(2,2)
    quad.material = drop_material
    droplets = MultiMesh.new()
    droplets.transform_format = MultiMesh.TRANSFORM_3D
    droplets.use_custom_data = true
    droplets.mesh = quad
    droplets.instance_count = DROPS
    droplets.visible_instance_count = 0
    spray = MultiMeshInstance3D.new()
    spray.multimesh = droplets
    spray.layers = 1 << 18
    spray.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
    add_child(spray)

func cache_faces(node: MeshInstance3D) -> void:
    var arrays := node.mesh.surface_get_arrays(0)
    var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
    var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
    var faces := PackedVector3Array()
    for index in indices:
        faces.append(node.global_transform * vertices[index])
    wet_faces[node] = faces
    node.tree_exiting.connect(func(): wet_faces.erase(node), CONNECT_ONE_SHOT)

func water_level(p: Vector3, radius: float, surfaces: Dictionary) -> float:
    var probe := Vector2(p.x,p.z)
    for node: MeshInstance3D in surfaces:
        var bounds := node.global_transform * node.get_aabb()
        if not node.is_visible_in_tree() or not bounds.grow(radius+.15).has_point(p):
            continue
        if not wet_faces.has(node):
            cache_faces(node)
        var faces: PackedVector3Array = wet_faces[node]
        for i in range(0,faces.size(),3):
            var a := faces[i]
            var b := faces[i+1]
            var c := faces[i+2]
            var normal := (b-a).cross(c-a)
            if absf(normal.y)<.001: continue
            if Geometry2D.point_is_inside_triangle(probe,Vector2(a.x,a.z),Vector2(b.x,b.z),Vector2(c.x,c.z)):
                var level := a.y-(normal.x*(p.x-a.x)+normal.z*(p.z-a.z))/normal.y
                if absf(level-p.y)<=radius+.06:
                    return level
    return INF

func splash(pos: Vector3, velocity: Vector3, strength: float, seconds: float) -> void:
    last_spray = seconds
    if wakes.size()==MAX_WAKES: wakes.pop_front()
    wakes.append(Vector4(pos.x,pos.z,seconds,strength))
    var forward := Vector3(velocity.x,0,velocity.z).normalized()
    var side := forward.cross(Vector3.UP)
    for i in range(3+roundi(6.0*strength)):
        var jet := side*rng.randf_range(-3.3,3.3)-forward*rng.randf_range(.25,2.1)
        jet.y = rng.randf_range(1.5,4.2)
        jet *= .42+.68*strength
        var start := pos+side*rng.randf_range(-.14,.14)+Vector3.UP*.08
        # The low, broad part of the fan stays at the contact patch while
        # faster individual drops separate above it.
        var mist := i%4==0
        if mist:
            jet *= Vector3(.82,.65,.82)
        var basis := Basis.IDENTITY.scaled(Vector3.ONE*2.0) if mist else Basis.IDENTITY
        droplets.set_instance_transform(next_drop,Transform3D(basis,start))
        droplets.set_instance_custom_data(next_drop,Color(jet.x,jet.y,jet.z,seconds))
        next_drop = (next_drop+1)%DROPS
        droplets.visible_instance_count = mini(droplets.visible_instance_count+1,DROPS)

func publish(surfaces: Dictionary) -> void:
    var packed := PackedVector4Array(wakes)
    packed.resize(MAX_WAKES)
    var bounds := Rect2()
    for i in wakes.size():
        var centre := Vector2(wakes[i].x,wakes[i].y)
        bounds = Rect2(centre,Vector2.ZERO) if i==0 else bounds.expand(centre)
    bounds = bounds.grow(3.8)
    var bound := {}
    for material: ShaderMaterial in surfaces.values():
        if bound.has(material):continue
        bound[material] = true
        material.set_shader_parameter("wake_count",wakes.size())
        if wakes.is_empty():continue
        material.set_shader_parameter("wake_points",packed)
        material.set_shader_parameter("wake_bounds",Vector4(bounds.position.x,bounds.position.y,bounds.end.x,bounds.end.y))

func reset(surfaces: Dictionary) -> void:
    if previous_time<0: return
    wheel_history.clear()
    wakes.clear()
    next_drop = 0
    droplets.visible_instance_count = 0
    previous_time = -1
    publish(surfaces)

func advance(seconds: float, eye: Vector3, surfaces: Dictionary) -> void:
    if seconds<previous_time or seconds-previous_time>.75: reset(surfaces)
    drop_material.set_shader_parameter("race_seconds",seconds)
    if seconds-last_spray>.58 and droplets.visible_instance_count>0:
        droplets.visible_instance_count = 0
        next_drop = 0
    if seconds-previous_time<.065: return
    var dt := seconds-previous_time
    previous_time = seconds
    var changed := false
    while not wakes.is_empty() and seconds-wakes[0].z>1.6:
        wakes.pop_front()
        changed = true
    var next := {}
    var accepted := PackedVector3Array()
    for wheel in get_tree().get_nodes_in_group("race_water_wheels"):
        if not wheel.is_visible_in_tree(): continue
        var bounds: AABB = wheel.get_aabb()
        var pos: Vector3 = wheel.global_transform*bounds.get_center()
        if eye.distance_squared_to(pos)>65.0*65.0:continue
        var duplicate := false
        for other in accepted:
            if other.distance_squared_to(pos)<.12:
                duplicate = true
                break
        if duplicate:continue
        accepted.append(pos)
        var key: int = wheel.get_instance_id()
        var last: Vector4 = wheel_history.get(key,Vector4(pos.x,pos.y,pos.z,-10.0))
        var delta := pos-Vector3(last.x,last.y,last.z)
        var speed := delta.length()/dt
        var emitted := last.w
        if speed>.55 and speed<100 and seconds-emitted>=clampf(.9/maxf(speed,.1),.12,.35):
            var level := water_level(pos,clampf(maxf(bounds.size.y,bounds.size.z)*.5,.18,.75),surfaces)
            if is_finite(level):
                splash(Vector3(pos.x,level,pos.z),delta/dt,clampf(speed/13.0,.15,1.0),seconds)
                emitted = seconds
                changed = true
        next[key] = Vector4(pos.x,pos.y,pos.z,emitted)
    wheel_history = next
    if changed: publish(surfaces)
