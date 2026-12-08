extends Node3D

var race_seconds := 0.0
var wheel_water := preload("res://wheel_water.gd").new()
var shore_map: ImageTexture
var shore_dirty := true
var enabled := true
var quality := 1
var source: Camera3D
var capture: SubViewport
var mirror: Camera3D
var surfaces: Dictionary[MeshInstance3D, ShaderMaterial] = {}

func initialize(camera: Camera3D) -> void:
    add_child(wheel_water)
    source = camera
    capture = SubViewport.new()
    capture.disable_3d = false
    capture.gui_disable_input = true
    capture.use_hdr_2d = true
    capture.render_target_update_mode = SubViewport.UPDATE_DISABLED
    add_child(capture)
    capture.world_3d = camera.get_world_3d()
    mirror = Camera3D.new()
    mirror.cull_mask = 1
    capture.add_child(mirror)
    mirror.current = true
    process_priority = 100
    set_process(true)

func add_surface(node: MeshInstance3D, material: ShaderMaterial) -> void:
    shore_dirty = true
    surfaces[node] = material
    material.set_shader_parameter("reflected_scene", capture.get_texture())
    node.tree_exiting.connect(func(): surfaces.erase(node), CONNECT_ONE_SHOT)

func _exit_tree() -> void:
    for material: ShaderMaterial in surfaces.values():
        material.set_shader_parameter("mirror_active", false)
        material.set_shader_parameter("reflected_scene", null)

func _process(_delta: float) -> void:
    if enabled:
        wheel_water.advance(race_seconds,source.global_position,surfaces)
    else:
        wheel_water.reset(surfaces)
    var best := INF
    var level := 0.0
    if enabled:
        var eye := source.global_position
        var planes := source.get_frustum()
        for node: MeshInstance3D in surfaces:
            if not node.is_visible_in_tree():
                continue
            var bounds := node.global_transform * node.get_aabb()
            var centre := bounds.get_center()
            if eye.y <= centre.y:
                continue
            var visible := true
            for plane: Plane in planes:
                if plane.distance_to(centre) > plane.normal.abs().dot(bounds.size)*.5:
                    visible = false
                    break
            if visible:
                var nearest := eye.clamp(bounds.position, bounds.end)
                var distance := eye.distance_squared_to(nearest)
                if distance < best:
                    best = distance
                    level = centre.y
    var active := best < INF
    for material: ShaderMaterial in surfaces.values():
        material.set_shader_parameter("mirror_active", active)
    if not active:
        capture.render_target_update_mode = SubViewport.UPDATE_DISABLED
        return
    if shore_dirty:
        bake_shoreline()
    var size_px := source.get_viewport().get_visible_rect().size
    # The surface already blurs five reflection taps. Reserve half resolution
    # for Cinematic; secondary views should leave room for 1440p combat effects.
    var scale := .5 if quality >= 2 else .375 if quality == 1 else .25
    capture.size = Vector2i((size_px*scale).round()).max(Vector2i(2,2))
    mirror.keep_aspect = source.keep_aspect
    mirror.set_perspective(source.fov,source.near,source.far)
    mirror.environment = source.environment
    var pose := source.global_transform
    var forward := (-pose.basis.z).bounce(Vector3.UP)
    var up := pose.basis.y.bounce(Vector3.UP)
    pose.origin.y = 2.0*level-pose.origin.y
    mirror.global_transform = Transform3D(Basis.looking_at(forward,up),pose.origin)
    RenderingServer.global_shader_parameter_set("water_mirror_height",level)
    capture.render_target_update_mode = SubViewport.UPDATE_ALWAYS

# The stock water UVs rotate between triangles. Weld coincident edges across
# mesh instances before rasterizing, so tile seams never receive beach treatment.
func bake_shoreline() -> void:
    shore_dirty = false
    var edges := {}
    var bounds := Rect2()
    var first := true
    for node: MeshInstance3D in surfaces:
        var arrays := node.mesh.surface_get_arrays(0)
        var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
        var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
        var triangles := {}
        for i in range(0,indices.size(),3):
            var points: Array[Vector2i] = []
            for corner in 3:
                var pos := node.global_transform * vertices[indices[i+corner]]
                var xz := Vector2(pos.x,pos.z)
                points.append(Vector2i((xz*20.0).round()))
                bounds = Rect2(xz,Vector2.ZERO) if first else bounds.expand(xz)
                first = false
            var face := points.duplicate()
            face.sort()
            if triangles.has(face):
                continue
            triangles[face] = true
            for corner in 3:
                var a := points[corner]
                var b := points[(corner+1)%3]
                if a == b:
                    continue
                var key := Vector4i(a.x,a.y,b.x,b.y) if a<b else Vector4i(b.x,b.y,a.x,a.y)
                edges[key] = null if edges.has(key) else points[(corner+2)%3]
    if first:
        return
    bounds = bounds.grow(7.0)
    var step_m := maxf(.45,bounds.size[bounds.size.max_axis_index()]/1536.0)
    var dims := Vector2i((bounds.size/step_m).ceil())
    var field := Image.create_empty(dims.x,dims.y,false,Image.FORMAT_RGB8)
    field.fill(Color(.5,.5,1.0))
    for key: Vector4i in edges:
        if edges[key] == null:
            continue
        var a := Vector2(key.x,key.y)/20.0
        var b := Vector2(key.z,key.w)/20.0
        var ab := b-a
        var outward := ab.orthogonal().normalized()
        if outward.dot(Vector2(edges[key])/20.0-a)>0.0:
            outward = -outward
        # Walk along the edge in short sections to bound work on long diagonals.
        var pieces := maxi(1,ceili(ab.length()/8.0))
        for part in pieces:
            var start := a+ab*float(part)/pieces
            var end := a+ab*float(part+1)/pieces
            var lo := Vector2i(((start.min(end)-Vector2.ONE*6.0-bounds.position)/step_m).floor()).max(Vector2i.ZERO)
            var hi := Vector2i(((start.max(end)+Vector2.ONE*6.0-bounds.position)/step_m).ceil()).min(dims)
            for y in range(lo.y,hi.y):
                for x in range(lo.x,hi.x):
                    var pos := bounds.position+(Vector2(x,y)+Vector2(.5,.5))*step_m
                    var t := clampf((pos-a).dot(ab)/ab.length_squared(),0.0,1.0)
                    var distance := pos.distance_to(a+t*ab)/6.0
                    if distance < field.get_pixel(x,y).b:
                        field.set_pixel(x,y,Color(outward.x*.5+.5,outward.y*.5+.5,distance))
    shore_map = ImageTexture.create_from_image(field)
    var size_m := Vector2(dims)*step_m
    for material: ShaderMaterial in surfaces.values():
        material.set_shader_parameter("shore_field",shore_map)
        material.set_shader_parameter("shore_bounds",Vector4(bounds.position.x,bounds.position.y,1.0/size_m.x,1.0/size_m.y))
