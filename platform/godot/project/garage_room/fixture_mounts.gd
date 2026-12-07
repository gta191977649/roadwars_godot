extends RefCounted

static func closest_on_segment(p: Vector3, a: Vector3, b: Vector3) -> Vector3:
    var edge := b-a
    return a+edge*clampf((p-a).dot(edge)/maxf(edge.length_squared(),1e-12),0.0,1.0)

static func closest_on_triangle(p: Vector3, a: Vector3, b: Vector3, c: Vector3) -> Vector3:
    var normal := (b-a).cross(c-a).normalized()
    var q := p-normal*normal.dot(p-a)
    if (b-a).cross(q-a).dot(normal) >= -.000001 and \
            (c-b).cross(q-b).dot(normal) >= -.000001 and \
            (a-c).cross(q-c).dot(normal) >= -.000001:
        return q
    var best := closest_on_segment(p,a,b)
    for candidate in [closest_on_segment(p,b,c),closest_on_segment(p,c,a)]:
        if p.distance_squared_to(candidate)<p.distance_squared_to(best): best = candidate
    return best

static func surfaces(root: Node) -> Array:
    var triangles := []
    var images := {}
    for node in root.find_children("*","MeshInstance3D",true,false):
        var mesh := node as MeshInstance3D
        if not mesh.is_visible_in_tree() or not mesh.mesh: continue
        for surface in mesh.mesh.get_surface_count():
            var material = mesh.get_active_material(surface)
            if not material is ShaderMaterial: continue
            var kind = material.get_shader_parameter("room_material_kind")
            if kind == null or int(kind)<=0: continue
            var texture: Texture2D = material.get_shader_parameter("diffuse_map")
            if not texture: continue
            if not images.has(texture):
                var image := texture.get_image()
                if image.is_compressed(): image.decompress()
                images[texture] = image
            var arrays := mesh.mesh.surface_get_arrays(surface)
            var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
            var uvs: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
            var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX] if arrays[Mesh.ARRAY_INDEX] != null else PackedInt32Array(range(vertices.size()))
            for i in range(0,indices.size(),3):
                var a: Vector3 = mesh.global_transform*vertices[indices[i]]
                var b: Vector3 = mesh.global_transform*vertices[indices[i+1]]
                var c: Vector3 = mesh.global_transform*vertices[indices[i+2]]
                if (b-a).cross(c-a).length_squared()<1e-10: continue
                triangles.append([a,b,c,uvs[indices[i]],uvs[indices[i+1]],uvs[indices[i+2]],images[texture],mesh])
    return triangles

static func contact(p: Vector3, triangles: Array) -> Dictionary:
    var best := {}
    var distance := 4.0 # Squared maximum bracket reach, in room world units.
    for triangle in triangles:
        var a: Vector3 = triangle[0]
        var u: Vector3 = triangle[1]-a
        var v: Vector3 = triangle[2]-a
        var q := closest_on_triangle(p,a,triangle[1],triangle[2])
        var d := p.distance_squared_to(q)
        if d >= distance: continue
        var offset := q-a
        var det := u.dot(u)*v.dot(v)-u.dot(v)*u.dot(v)
        var x := (offset.dot(u)*v.dot(v)-offset.dot(v)*u.dot(v))/det
        var y := (offset.dot(v)*u.dot(u)-offset.dot(u)*u.dot(v))/det
        var uv: Vector2 = triangle[3]+(triangle[4]-triangle[3])*x+(triangle[5]-triangle[3])*y
        var image: Image = triangle[6]
        var alpha := image.get_pixel(posmod(floori(uv.x*image.get_width()),image.get_width()),
            posmod(floori(uv.y*image.get_height()),image.get_height())).a
        if alpha < .9: continue
        var normal := u.cross(v).normalized()
        if normal.dot(p-q)<0.0: normal = -normal
        best = {"point":q,"normal":normal,"surface":triangle[7]}
        distance = d
    return best

static func axis_basis(axis: Vector3) -> Basis:
    var y := axis.normalized()
    var reference := Vector3.RIGHT if absf(y.dot(Vector3.UP))>.98 else Vector3.UP
    var x := reference.cross(y).normalized()
    return Basis(x,y,x.cross(y).normalized())

static func attach(lamp: SpotLight3D, triangles: Array, target: Vector3) -> bool:
    var rear := lamp.to_global(Vector3(0,0,.11))
    var hit := contact(rear,triangles)
    if hit.is_empty(): return false
    # Halo sprites can sit well away from a wall. Seat the entire emitting
    # fixture beside the surface instead of suspending it from a long rod.
    lamp.global_position = hit.point+hit.normal*.20
    var direction := lamp.global_position.direction_to(target)
    lamp.look_at(target,Vector3.RIGHT if absf(direction.y)>.98 else Vector3.UP)
    rear = lamp.to_global(Vector3(0,0,.11))
    var material: Material = lamp.get_node("LampHousing").material_override
    var plate := MeshInstance3D.new()
    plate.name = "MountPlate"
    var box := BoxMesh.new()
    box.size = Vector3(.16,.018,.16)
    plate.mesh = box
    plate.material_override = material
    plate.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
    lamp.add_child(plate)
    plate.global_transform = Transform3D(axis_basis(hit.normal),hit.point+hit.normal*.005)
    var end: Vector3 = hit.point+hit.normal*.015
    var arm := MeshInstance3D.new()
    arm.name = "MountArm"
    var rod := CylinderMesh.new()
    rod.top_radius = .014
    rod.bottom_radius = .014
    rod.height = maxf(.008,rear.distance_to(end))
    rod.radial_segments = 12
    arm.mesh = rod
    arm.material_override = material
    arm.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
    lamp.add_child(arm)
    arm.global_transform = Transform3D(axis_basis(end-rear if rear.distance_to(end)>.0001 else hit.normal),(rear+end)*.5)
    lamp.set_meta("mount_surface",hit.surface.get_path())
    lamp.set_meta("mount_contact",hit.point)
    lamp.set_meta("mount_normal",hit.normal)
    return true
