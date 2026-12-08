shader_type spatial;
render_mode blend_add, unshaded, cull_disabled, depth_draw_never, shadows_disabled, fog_disabled;
uniform sampler2D depth_texture : hint_depth_texture, filter_nearest, repeat_disable;
uniform float fog_density;
uniform float intensity = 1.0;
uniform float angular_radius = 0.002;
uniform float max_distance = 150.0;
uniform vec3 light_colour : source_color = vec3(.88,.94,1.0);
instance uniform float world_radius = 0.5;
instance uniform float headlight_brightness = 1.0;
varying flat float visibility;
varying flat vec2 source_uv;
varying flat float source_depth;
void vertex() {
    vec3 centre = MODEL_MATRIX[3].xyz;
    vec4 source_view = VIEW_MATRIX * vec4(centre,1.0);
    vec4 source_clip = PROJECTION_MATRIX * source_view;
    source_uv = source_clip.xy / source_clip.w * .5 + .5;
    source_depth = -source_view.z;
    vec3 eye = INV_VIEW_MATRIX[3].xyz - centre;
    float distance_to_eye = max(0.01, length(eye));
    float direction = dot(-normalize(MODEL_MATRIX[2].xyz), eye / distance_to_eye);
    visibility = smoothstep(0.04,0.86,direction)
                 * exp(-fog_density*distance_to_eye)
                 * (1.0-smoothstep(max_distance*.65,max_distance,distance_to_eye));
    // Every pixel uses the same source-depth visibility. Sample it once per
    // vertex instead of repeating nine depth fetches across each lamp halo.
#if CURRENT_RENDERER != RENDERER_COMPATIBILITY
    float seen = 0.0;
    if (visibility > .001 && source_depth > 0.0) {
        for (int y=-1; y<=1; y++) for (int x=-1; x<=1; x++) {
            vec2 sample_uv = clamp(source_uv+vec2(float(x),float(y))*1.5/VIEWPORT_SIZE,vec2(0.0),vec2(1.0));
            float depth = textureLod(depth_texture,sample_uv,0.0).r;
            vec4 point = INV_PROJECTION_MATRIX*vec4(sample_uv*2.0-1.0,mix(CLIP_SPACE_FAR,1.0,depth),1.0);
            seen += smoothstep(-.08,.06,-point.z/point.w-source_depth)/9.0;
        }
    }
    visibility *= seen;
#endif
    float boost = clamp(headlight_brightness-1.0,0.0,1.0);
    float radius = min(world_radius + distance_to_eye*angular_radius,
                       distance_to_eye*mix(.035,.044,boost));
    vec3 offset = mat3(INV_VIEW_MATRIX) * vec3(VERTEX.xy*radius*2.0,0.0);
    POSITION = PROJECTION_MATRIX * VIEW_MATRIX * vec4(centre + offset,1.0);
}
void fragment() {
    float radius = length(UV*2.0-1.0);
    float visible = visibility;
    if (radius >= 1.0 || visible < .001) discard;
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY
    // Compatibility exposes the scene depth buffer only to fragments.
    float seen = 0.0;
    if (source_depth > 0.0) {
        for (int y=-1; y<=1; y++) for (int x=-1; x<=1; x++) {
            vec2 sample_uv = clamp(source_uv+vec2(float(x),float(y))*1.5/VIEWPORT_SIZE,vec2(0.0),vec2(1.0));
            float depth = textureLod(depth_texture,sample_uv,0.0).r;
            vec4 point = INV_PROJECTION_MATRIX*vec4(sample_uv*2.0-1.0,mix(CLIP_SPACE_FAR,1.0,depth),1.0);
            seen += smoothstep(-.08,.06,-point.z/point.w-source_depth)/9.0;
        }
    }
    visible *= seen;
    if (visible < .001) discard;
#endif
    vec2 p = UV*2.0-1.0;
    float boost = clamp(headlight_brightness-1.0,0.0,1.0);
    float core = exp(-radius*radius*mix(65.0,48.0,boost));
    float halo = exp(-radius*radius*mix(10.0,8.0,boost))*(1.0-smoothstep(.65,1.0,radius));
    float streak = exp(-abs(p.y)*55.0-abs(p.x)*5.0)*(1.0-smoothstep(.7,1.0,radius));
    ALBEDO=mix(light_colour,vec3(1.0),core)*intensity*2.6*headlight_brightness;
    ALPHA=visible*(.95*core+mix(.22,.30,boost)*halo+mix(.035,.055,boost)*streak);
}
