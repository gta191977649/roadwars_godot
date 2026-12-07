extends MeshInstance3D
# Loading-time refinement of the authored footprint; only the vertex shader animates it.
const MAX_EDGE := 2.0
const DISPLACEMENT_MARGIN := .5
const SHORE_BLEND := 4.0
var source_mesh: ArrayMesh
var wave_mesh: ArrayMesh
var source_margin := 0.0

func initialize_water_surface(enabled: bool) -> void:
    source_mesh = mesh
    source_margin = extra_cull_margin
    configure_water_surface(enabled)

func configure_water_surface(enabled: bool) -> void:
    if enabled and not wave_mesh:
        wave_mesh = refine_surface(source_mesh)
    mesh = wave_mesh if enabled else source_mesh
    extra_cull_margin = source_margin + DISPLACEMENT_MARGIN if enabled else source_margin

func matches_source_mesh(source: Mesh, enabled: bool) -> bool:
    return source_mesh == source and mesh == (wave_mesh if enabled else source_mesh)

func refine_surface(source: ArrayMesh) -> ArrayMesh:
    var result := ArrayMesh.new()
    for surface in source.get_surface_count():
        var arrays := source.surface_get_arrays(surface)
        var positions: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
        var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]
        var colors: PackedColorArray = arrays[Mesh.ARRAY_COLOR]
        var uvs: PackedVector2Array = arrays[Mesh.ARRAY_TEX_UV]
        var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
        var edges := {}
        for i in range(0,indices.size(),3):
            for j in 3:
                var a := Vector2(positions[indices[i+j]].x,positions[indices[i+j]].z)
                var b := Vector2(positions[indices[i+(j+1)%3]].x,positions[indices[i+(j+1)%3]].z)
                var ka := Vector2i((a*1000.0).round())
                var kb := Vector2i((b*1000.0).round())
                var key := Vector4i(ka.x,ka.y,kb.x,kb.y) if ka < kb else Vector4i(kb.x,kb.y,ka.x,ka.y)
                if edges.has(key): edges[key][2] += 1
                else: edges[key] = [a,b,1]
        var boundary: Array = []
        for edge in edges.values():
            if edge[2] == 1: boundary.append(edge)
        var vertices: Array = []
        for i in positions.size():
            vertices.append([positions[i], normals[i] if not normals.is_empty() else Vector3.DOWN,
                colors[i] if not colors.is_empty() else Color.WHITE,
                uvs[i] if not uvs.is_empty() else Vector2.ZERO])
        var tool := SurfaceTool.new()
        tool.begin(Mesh.PRIMITIVE_TRIANGLES)
        tool.set_custom_format(0,SurfaceTool.CUSTOM_RGB_FLOAT)
        var pending: Array = []
        for i in range(0,indices.size(),3):
            pending.append([vertices[indices[i]],vertices[indices[i+1]],vertices[indices[i+2]]])
        while not pending.is_empty():
            var triangle: Array = pending.pop_back()
            var edge := 0
            var longest := 0.0
            for i in 3:
                var length: float = triangle[i][0].distance_squared_to(triangle[(i+1)%3][0])
                if length > longest:
                    longest = length
                    edge = i
            if longest > MAX_EDGE*MAX_EDGE:
                var a: Array = triangle[edge]
                var b: Array = triangle[(edge+1)%3]
                var c: Array = triangle[(edge+2)%3]
                var midpoint := [(a[0]+b[0])*.5,(a[1]+b[1]).normalized(),
                    a[2].lerp(b[2],.5),a[3].lerp(b[3],.5)]
                pending.append([a,midpoint,c])
                pending.append([midpoint,b,c])
            else:
                for vertex in triangle:
                    # Keep the authored shoreline/glass junction watertight. Store the taper
                    # and its gradient once; the GPU applies the same envelope to wave normals.
                    var point := Vector2(vertex[0].x,vertex[0].z)
                    var distance := INF
                    var toward := Vector2.ZERO
                    for border in boundary:
                        var nearest := Geometry2D.get_closest_point_to_segment(point,border[0],border[1])
                        var delta := point-nearest
                        var d := delta.length()
                        if d < distance:
                            distance = d
                            toward = delta/maxf(d,.00001)
                    var t := clampf(distance/SHORE_BLEND,0.0,1.0)
                    var fade := t*t*(3.0-2.0*t)
                    var gradient := toward*(6.0*t*(1.0-t)/SHORE_BLEND)
                    tool.set_custom(0,Color(fade,gradient.x,gradient.y,0))
                    tool.set_normal(vertex[1])
                    tool.set_color(vertex[2])
                    tool.set_uv(vertex[3])
                    tool.add_vertex(vertex[0])
        tool.index()
        tool.set_material(source.surface_get_material(surface))
        tool.commit(result)
    return result
