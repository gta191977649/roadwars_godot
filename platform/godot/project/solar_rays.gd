extends MeshInstance3D

# Only the smooth solar integral uses this native interpolation grid. Scene
# rendering, depth, the solar core and glare still use the full-size viewport.
const FIELD_PITCH := 8.0
const MAX_STEPS := Vector2i(512,288)
var field_material: ShaderMaterial
var field_mesh: PlaneMesh
var glare_mesh: PlaneMesh
var field_steps := Vector2i.ZERO
var field_active := true
var field_supported := true
var grid_rebuilds := 0

func initialize(material: ShaderMaterial) -> void:
    field_material = material
    # POSITION writes clip space; the native mesh bounds do not describe the
    # visible effect. Scene depth supplies its occlusion instead of object culling.
    ignore_occlusion_culling = true
    extra_cull_margin = 16384.0
    # Compatibility does not expose the native scene depth in vertex shaders.
    field_supported = RenderingServer.get_current_rendering_method() != "gl_compatibility"
    glare_mesh = PlaneMesh.new()
    glare_mesh.size = Vector2(2,2)
    glare_mesh.material = material
    mesh = glare_mesh
    get_viewport().size_changed.connect(_update_grid)
    _update_grid()

func configure_rays(enabled: bool) -> void:
    if field_active == enabled: return
    field_active = enabled
    _update_grid()

func _update_grid() -> void:
    if not field_material: return
    if not field_active or not field_supported:
        mesh = glare_mesh
        return
    var extent := Vector2(get_viewport().get_texture().get_size())
    if extent.x <= 0 or extent.y <= 0: return
    var steps := Vector2i(ceili(extent.x/FIELD_PITCH),ceili(extent.y/FIELD_PITCH))
    steps = steps.clamp(Vector2i.ONE,MAX_STEPS)
    if not field_mesh or field_steps != steps:
        field_steps = steps
        field_mesh = PlaneMesh.new()
        field_mesh.size = Vector2(2,2)
        field_mesh.subdivide_width = steps.x-1
        field_mesh.subdivide_depth = steps.y-1
        field_mesh.material = field_material
        grid_rebuilds += 1
    mesh = field_mesh
