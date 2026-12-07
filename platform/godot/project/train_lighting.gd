extends Node3D

var camera: Camera3D
var weather: Node3D
var sources: Array[MeshInstance3D] = []

func initialize(view: Camera3D, lighting: Node3D) -> void:
    camera = view
    weather = lighting
    if not weather: return
    var lens := StandardMaterial3D.new()
    lens.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    lens.albedo_color = Color(1,.88,.65)
    lens.emission_enabled = true
    lens.emission = Color(1,.74,.40)
    lens.emission_energy_multiplier = 2.
    var shape := QuadMesh.new()
    shape.size = Vector2(.26,.20)
    shape.material = lens
    for mesh in get_tree().get_nodes_in_group("underground_train_parts"):
        var label := String(mesh.get_parent().name)
        if not label.begins_with("RotObject_"): continue
        var rate := label.get_slice("_",1).to_float()
        var arrays: Array = mesh.mesh.surface_get_arrays(0)
        var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
        var uv: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
        var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
        var positions: Array[Vector3] = []
        # Lower twin lamps in the stock xTrain atlas. UV barycentrics keep the
        # attachment on each authored cab face, independent of track rotation.
        for target in [Vector2(13.5,157.5)/256.,Vector2(59.5,157.5)/256.]:
            for i in range(0,indices.size(),3):
                var a := indices[i]
                var b := indices[i+1]
                var c := indices[i+2]
                # Do not match the same UV point inside a repeated side-panel tile.
                if maxf(uv[a].x,maxf(uv[b].x,uv[c].x)) > .30: continue
                var u := uv[b]-uv[a]
                var v := uv[c]-uv[a]
                var det := u.cross(v)
                if absf(det) < .00001: continue
                var q: Vector2 = target-uv[a]
                var x: float = q.cross(v)/det
                var y: float = u.cross(q)/det
                if x < -.001 or y < -.001 or x+y > 1.001: continue
                var p: Vector3 = vertices[a]+(vertices[b]-vertices[a])*x+(vertices[c]-vertices[a])*y
                var normal := (vertices[b]-vertices[a]).cross(vertices[c]-vertices[a]).normalized()
                if normal.dot(p-mesh.get_aabb().get_center()) < 0: normal = -normal
                var velocity := -rate*Vector3.UP.cross(p)
                if normal.dot(velocity) <= 0: continue
                var duplicate := false
                for previous in positions:
                    if previous.distance_squared_to(p) < .04: duplicate = true
                if duplicate: continue
                positions.append(p)
                var source := MeshInstance3D.new()
                source.name = "TrainHeadlamp"
                source.mesh = shape
                source.transform = Transform3D(Basis.looking_at(normal,Vector3.UP),p+normal*.12)
                source.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
                source.set_meta("headlight_energy_scale",1.6)
                source.add_to_group("underground_train_headlamps")
                source.tree_exiting.connect(_release_source.bind(source))
                mesh.add_child(source,true)
                sources.append(source)
                weather.add_emitter(source)
        # The atlas repeats the cab art on every carriage. Only the leading cab
        # in the direction of the existing circular animation carries headlights.
        var radial: Vector3 = mesh.get_aabb().get_center()
        radial.y = 0
        var leading := -INF
        var attached: Array[MeshInstance3D] = []
        for source in sources:
            if source.get_parent() != mesh: continue
            attached.append(source)
            var p := source.position
            p.y = 0
            leading = maxf(leading,-signf(rate)*radial.signed_angle_to(p,Vector3.UP))
        for source in attached:
            var p := source.position
            p.y = 0
            if -signf(rate)*radial.signed_angle_to(p,Vector3.UP) < leading-.002:
                weather.remove_emitter(source)
                sources.erase(source)
                source.free()

func _release_source(source: MeshInstance3D) -> void:
    if is_instance_valid(weather): weather.remove_emitter(source)

func _exit_tree() -> void:
    for source in sources:
        if not is_instance_valid(source): continue
        if is_instance_valid(weather): weather.remove_emitter(source)
        source.free()
    sources.clear()
