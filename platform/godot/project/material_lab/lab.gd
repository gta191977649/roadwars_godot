extends Node3D

const ROOT := "res://material_lab/"
const USER_DIR := "user://material_lab/"
const APPROVED := USER_DIR + "approved.cfg"
const TYPES := ["compacted_dirt", "loose_dirt", "gravel", "asphalt", "grass", "concrete",
    "brick", "stone", "sand", "snow", "ice", "wood", "rubber", "metal", "car_paint", "glass", "unknown"]
const MODES := ["Original", "Flat", "Archived", "Procedural", "Scanned", "Authored"]
const DRY := ["compacted_dirt", "loose_dirt", "gravel", "asphalt", "concrete", "brick", "stone", "sand", "snow", "grass"]
const DEFAULTS := {"strength": .72, "meso": .8, "micro": .44, "meso_scale": 1.,
    "micro_scale": 1., "authored_file": "", "fade_start": 5., "fade_end": 24., "aa": .55}
var manifest := ConfigFile.new()
var approved := ConfigFile.new()
var surfaces := {}
var overrides := {}
var textures := {}
var message := ""
var panel: Node
var flat: ImageTexture

func initialize():
    if manifest.load(ROOT+"manifest.cfg") != OK:
        push_error("Material manifest could not be read")
    if FileAccess.file_exists(APPROVED) and approved.load(APPROVED) != OK:
        push_error("Invalid approved material manifest")
    var image := Image.create_empty(2,2,false,Image.FORMAT_RGB8)
    image.fill(Color(.5,.5,1))
    flat = ImageTexture.create_from_image(image)

func has_surface(id: String) -> bool:
    return manifest.has_section_key("materials",id) or approved.has_section_key("materials",id) or approved.has_section_key("approved",id)

func classify(id: String, region: String = "base") -> String:
    id = id.to_lower()
    if id.begins_with("cars/"):
        for group in ["body","wheel"]:
            if id.get_file() in manifest.get_value("vehicle_atlases",group):
                return manifest.get_value("vehicle_atlases",group+"_regions").get(region,"unknown")
    return approved.get_value("materials",id,manifest.get_value("materials",id,"unknown"))

func register_surface(id: String, mat: ShaderMaterial):
    if not has_surface(id): return
    if not surfaces.has(id): surfaces[id] = {}
    surfaces[id][mat.get_instance_id()] = weakref(mat)
    bind_profile(mat,id,settings(id))

# Generate a MikkTSpace frame per corner before reindexing. An indexed vertex can
# belong to triangles with opposite UV orientation. Keep all its colour/UV seams.
func with_tangents(arrays: Array) -> Array:
    var tool := SurfaceTool.new()
    tool.create_from_arrays(arrays)
    tool.deindex()
    tool.generate_tangents()
    tool.index()
    return tool.commit_to_arrays()

func defaults(kind: String) -> Dictionary:
    var values := DEFAULTS.duplicate()
    values.kind = kind
    for key in ["roughness","metallic","specular","width","height_mm","projection"]:
        values[key] = manifest.get_value(kind,key)
    return values

func settings(id: String) -> Dictionary:
    if overrides.has(id): return overrides[id].duplicate()
    var kind := classify(id)
    if kind not in TYPES: kind = "unknown"
    var row: Dictionary = approved.get_value("approved",id,{})
    if row.get("kind",kind) in TYPES: kind = row.get("kind",kind)
    var values := defaults(kind)
    values.source = "Disabled"
    if manifest.has_section_key("materials",id):
        values.source = "Procedural"
        var strengths: Dictionary = manifest.get_value("track_strength",id.get_slice("/",1),{})
        values.strength = strengths.get(kind,values.strength)
        values.merge(manifest.get_value("surfaces",id,{}),true)
    for key in values:
        if row.has(key) and typeof(values[key]) == typeof(row[key]): values[key] = row[key]
    if values.source not in ["Flat","Procedural","Scanned","Authored"]: values.source = "Disabled"
    return values

func normal_asset(path: String) -> Texture2D:
    if textures.has(path): return textures[path]
    var texture: Texture2D
    if path.begins_with("res://") and ResourceLoader.exists(path):
        texture = load(path)
    elif path.is_absolute_path() and FileAccess.file_exists(path):
        var img := Image.load_from_file(path)
        if img and not img.is_empty():
            img.convert(Image.FORMAT_RGB8)
            img.generate_mipmaps(true)
            texture = ImageTexture.create_from_image(img)
    if texture: textures[path] = texture
    return texture

func asset_path(id: String, p: Dictionary) -> String:
    match p.source:
        "Procedural": return ROOT+p.kind+"_meso.png"
        "Scanned":
            if p.kind == "gravel": return ROOT+"gravel_scan.png"
            if p.kind in ["compacted_dirt","loose_dirt"]: return ROOT+"dirt_scan.png"
        "Authored":
            if not p.authored_file.is_empty(): return p.authored_file
            return USER_DIR+"authored/"+id.get_basename()+".png"
        "Archived":
            return USER_DIR+p.source.to_lower()+"/"+id.get_basename()+".png"
    return ""

func bind_profile(mat: ShaderMaterial, id: String, p: Dictionary) -> bool:
    mat.set_shader_parameter("relief_active",false)
    if p.source in ["Disabled","Original"]: return true
    var meso_map: Texture2D = flat
    var micro_map: Texture2D = flat
    if p.source != "Flat":
        var path := asset_path(id,p)
        meso_map = normal_asset(path)
        if not meso_map: return false
        if p.source in ["Procedural","Scanned"]:
            micro_map = normal_asset(ROOT+p.kind+"_micro.png")
            if not micro_map: return false
    var baked_width: float = manifest.get_value(p.kind,"width",1.)
    var meso_width := baked_width
    if p.source == "Scanned": meso_width = 2.3 if p.kind == "gravel" else 1.3
    var master := clampf(p.strength,0,2)*clampf(p.height_mm,.01,30)/float(manifest.get_value(p.kind,"height_mm",1.))
    var ms := clampf(p.meso_scale,.1,8.)
    var us := clampf(p.micro_scale,.1,8.)
    var archived: bool = p.source == "Archived"
    var authored: bool = p.source == "Authored"
    var planar: bool = p.projection == "World XZ" and not (archived or authored)
    var scale_units := 1./meso_width if planar else 1.
    var dry: bool = p.kind in DRY
    var rough := clampf(p.roughness,.65 if dry else .08,1.)
    mat.set_shader_parameter("relief_meso",meso_map)
    mat.set_shader_parameter("relief_micro",micro_map)
    mat.set_shader_parameter("relief_layers",Vector4(1. if archived or authored else ms*scale_units,
        us*4./baked_width if planar else us*4., 1. if archived else master*p.meso*(1. if authored else ms),
        0. if archived or authored else master*p.micro*us))
    mat.set_shader_parameter("relief_finish",Vector4(rough,0. if dry else clampf(p.metallic,0,1),
        clampf(p.specular,0,.6),clampf(p.aa,0,1)))
    var start := maxf(p.fade_start,0)
    mat.set_shader_parameter("relief_fade",Vector2(start,maxf(start+.1,p.fade_end)))
    mat.set_shader_parameter("relief_planar",planar)
    mat.set_shader_parameter("relief_active",true)
    return true

func apply(id: String, p: Dictionary) -> bool:
    if not surfaces.has(id) or not p.kind in TYPES: return false
    var ok := true
    for handle in surfaces[id].keys():
        var mat: ShaderMaterial = surfaces[id][handle].get_ref()
        if mat: ok = bind_profile(mat,id,p) and ok
        else: surfaces[id].erase(handle)
    overrides[id] = p.duplicate()
    message = "" if ok else "Map unavailable: "+asset_path(id,p)
    return ok

func approve(id: String, p: Dictionary) -> bool:
    if p.source in ["Original","Archived"] or not apply(id,p):
        message = "Choose an available production source before saving."
        return false
    if DirAccess.make_dir_recursive_absolute(USER_DIR) != OK:
        message = "Cannot create material profile directory."
        return false
    var next := ConfigFile.new()
    if FileAccess.file_exists(APPROVED) and next.load(APPROVED) != OK:
        message = "Cannot read the existing material manifest."
        return false
    var saved := p.duplicate()
    if p.source == "Authored" and not p.authored_file.is_empty() and not p.authored_file.begins_with(USER_DIR):
        # Keep an immutable copy so approving another texture cannot replace this one.
        var directory := USER_DIR+"authored/"
        var dest := directory+FileAccess.get_sha256(p.authored_file)+".png"
        if DirAccess.make_dir_recursive_absolute(directory) != OK or (not FileAccess.file_exists(dest) and DirAccess.copy_absolute(p.authored_file,dest) != OK):
            message = "Could not store the approved normal."
            return false
        saved.authored_file = dest
    next.set_value("approved",id,saved)
    if next.save(APPROVED+".tmp") != OK or DirAccess.rename_absolute(APPROVED+".tmp",APPROVED) != OK:
        message = "Could not save material profile."
        return false
    approved = next
    message = "Saved to "+APPROVED
    return true

func selected_material(id: String) -> ShaderMaterial:
    for ref in surfaces.get(id,{}).values():
        if ref.get_ref(): return ref.get_ref()
    return null

func open_lab():
    if panel:
        return
    panel = preload("res://material_lab/panel.gd").new()
    add_child(panel)
    panel.setup(self)

func close_lab():
    var changed := overrides.keys()
    overrides.clear()
    for id in changed:
        apply(id,settings(id))
    overrides.clear()
    if panel: panel.queue_free()
    panel = null
