shader_type spatial;
render_mode blend_add, unshaded, cull_disabled, depth_draw_never, shadows_disabled, fog_disabled;
uniform sampler2D light_history : filter_nearest, repeat_disable;
uniform float fog_density;
uniform float intensity = 1.0;
uniform float angular_radius = 0.002;
uniform float max_distance = 150.0;
instance uniform int light_slot = 1;
instance uniform float world_radius = 0.5;
varying flat float visibility;
void vertex() {
    vec3 centre = MODEL_MATRIX[3].xyz;
    vec3 eye = INV_VIEW_MATRIX[3].xyz - centre;
    float distance_to_eye = max(0.01, length(eye));
    float direction = dot(-normalize(MODEL_MATRIX[2].xyz), eye / distance_to_eye);
    visibility = smoothstep(0.04,0.86,direction)
                 * exp(-fog_density*distance_to_eye)
                 * (1.0-smoothstep(max_distance*.65,max_distance,distance_to_eye));
    float radius = min(world_radius + distance_to_eye*angular_radius, distance_to_eye*.035);
    vec3 offset = mat3(INV_VIEW_MATRIX) * vec3(VERTEX.xy*radius*2.0,0.0);
    POSITION = PROJECTION_MATRIX * VIEW_MATRIX * vec4(centre + offset,1.0);
}
void fragment() {
    float radius = length(UV*2.0-1.0);
    float visible = texelFetch(light_history,ivec2(light_slot,0),0).r * visibility;
    if (radius >= 1.0 || visible < .001) discard;
    float core = exp(-radius*radius*45.0);
    float halo = exp(-radius*radius*9.0)*(1.0-smoothstep(.65,1.0,radius));
    vec3 tint=vec3(1.0,.86,.69);
    ALBEDO=tint*intensity;
    ALPHA=visible*(.85*core+.17*halo);
}
