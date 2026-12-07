extends Node3D

func initialize(focus: Vector3, key: SpotLight3D) -> void:
    var particles := GPUParticles3D.new()
    particles.name = "AirborneDust"
    particles.amount = 96
    particles.lifetime = 12.0
    particles.preprocess = 12.0
    particles.randomness = .7
    particles.fixed_fps = 30
    particles.visibility_aabb = AABB(Vector3(-3,-2,-3),Vector3(6,4,6))
    # Airborne detail belongs only to the main view, not room reflections.
    particles.layers = 4
    particles.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
    var motion := ParticleProcessMaterial.new()
    motion.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
    motion.emission_box_extents = Vector3(2.2,1.25,2.2)
    motion.direction = Vector3(.12,-1,.08)
    motion.spread = 35.0
    motion.gravity = Vector3.ZERO
    motion.initial_velocity_min = .025
    motion.initial_velocity_max = .055
    motion.scale_min = .45
    motion.scale_max = 1.0
    var fade := Gradient.new()
    fade.offsets = PackedFloat32Array([0,.16,.80,1])
    fade.colors = PackedColorArray([Color(1,1,1,0),Color.WHITE,Color.WHITE,Color(1,1,1,0)])
    var ramp := GradientTexture1D.new()
    ramp.gradient = fade
    motion.color_ramp = ramp
    particles.process_material = motion
    var shader := Shader.new()
    shader.code = """shader_type spatial;
render_mode unshaded, blend_add, cull_disabled, depth_draw_never, fog_disabled;
uniform vec3 light_position;
uniform vec3 light_axis;
uniform float cone_cos;
uniform vec3 dust_colour : source_color;
varying vec3 centre;
varying float fade;
void vertex() {
    centre = MODEL_MATRIX[3].xyz;
    fade = COLOR.a;
    MODELVIEW_MATRIX = VIEW_MATRIX * mat4(
        INV_VIEW_MATRIX[0]*length(MODEL_MATRIX[0].xyz),
        INV_VIEW_MATRIX[1]*length(MODEL_MATRIX[1].xyz),
        INV_VIEW_MATRIX[2]*length(MODEL_MATRIX[2].xyz),MODEL_MATRIX[3]);
}
void fragment() {
    vec2 p = UV*2.0-1.0;
    float soft = exp(-dot(p,p)*4.0)*(1.0-smoothstep(.45,1.0,length(p)));
    vec3 incoming = normalize(centre-light_position);
    float lit = smoothstep(cone_cos,min(.999,cone_cos+.13),dot(incoming,light_axis));
    float phase = .35+.65*pow(max(dot(normalize(CAMERA_POSITION_WORLD-centre),incoming),0.0),2.0);
    ALBEDO = dust_colour;
    ALPHA = .065*soft*fade*phase*(.12+.88*lit);
}"""
    var material := ShaderMaterial.new()
    material.shader = shader
    material.set_shader_parameter("light_position",key.global_position)
    material.set_shader_parameter("light_axis",-key.global_basis.z.normalized())
    material.set_shader_parameter("cone_cos",cos(deg_to_rad(key.spot_angle)))
    material.set_shader_parameter("dust_colour",Color(1.,.84,.62))
    var quad := QuadMesh.new()
    quad.size = Vector2(.016,.016)
    quad.material = material
    particles.draw_pass_1 = quad
    add_child(particles)
    particles.global_position = focus+Vector3.UP*.4
