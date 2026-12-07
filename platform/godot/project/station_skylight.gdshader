shader_type spatial;
render_mode unshaded, blend_add, cull_front, depth_draw_never, depth_test_disabled, fog_disabled;
uniform sampler2D opaque_depth : hint_depth_texture, filter_nearest, repeat_disable;
uniform sampler2D opening_map : filter_linear, repeat_disable;
uniform vec4 opening_bounds;
uniform float opening_top;
uniform vec3 half_size;
uniform vec3 sun_direction;
uniform vec3 sun_colour : source_color;
uniform float strength;
uniform int ray_samples = 16;
varying vec3 exit_world;

void vertex() { exit_world=(MODEL_MATRIX*vec4(VERTEX,1.0)).xyz; }
float aperture_at(vec3 p) {
    float height=opening_top;
    vec4 aperture=vec4(0.0);
    for (int j=0;j<3;j++) {
        float t=(height-p.y)/max(.05,sun_direction.y);
        if (t<0.0 || t>32.0) return 0.0;
        vec2 uv=(p.xz+sun_direction.xz*t-opening_bounds.xy)/opening_bounds.zw;
        if (any(lessThan(uv,vec2(0.0))) || any(greaterThanEqual(uv,vec2(1.0)))) return 0.0;
        aperture=textureLod(opening_map,uv,0.0);
        height=aperture.g;
    }
    // Frost diffuses the grille projection over a small physical footprint.
    // Keep exterior visibility from the central ray so blockers remain effective.
    float t=(height-p.y)/max(.05,sun_direction.y);
    vec2 uv=(p.xz+sun_direction.xz*t-opening_bounds.xy)/opening_bounds.zw;
    vec2 spread=vec2(.06)/opening_bounds.zw;
    float transmission=aperture.r*.7;
    transmission+=textureLod(opening_map,uv+vec2(spread.x,0.0),0.0).r*.075;
    transmission+=textureLod(opening_map,uv-vec2(spread.x,0.0),0.0).r*.075;
    transmission+=textureLod(opening_map,uv+vec2(0.0,spread.y),0.0).r*.075;
    transmission+=textureLod(opening_map,uv-vec2(0.0,spread.y),0.0).r*.075;
    // Suppress dim grille-edge leakage instead of lifting the whole room's haze.
    float beam=.58*smoothstep(.22,.95,transmission/.58);
    return beam*aperture.b;
}
void fragment() {
    vec3 eye=CAMERA_POSITION_WORLD;
    vec3 ray=normalize(exit_world-eye);
    vec3 local_eye=eye-MODEL_MATRIX[3].xyz;
    vec3 inverse_ray=mix(vec3(-1.0),vec3(1.0),step(vec3(0.0),ray))/max(abs(ray),vec3(.00001));
    vec3 near_box=(-half_size-local_eye)*inverse_ray;
    vec3 far_box=(half_size-local_eye)*inverse_ray;
    vec3 entry=min(near_box,far_box);
    float start=max(0.0,max(entry.x,max(entry.y,entry.z)));
    float depth=textureLod(opaque_depth,SCREEN_UV,0.0).r;
    vec4 opaque=INV_PROJECTION_MATRIX*vec4(SCREEN_UV*2.0-1.0,mix(CLIP_SPACE_FAR,1.0,depth),1.0);
    float stop=min(length(exit_world-eye),length(opaque.xyz)/max(abs(opaque.w),.00001));
    float span=min(stop-start,32.0);
    if (span<=0.0 || strength<=0.0) discard;
    float sum=0.0;
    float jitter=fract(sin(dot(FRAGCOORD.xy,vec2(12.9898,78.233)))*43758.5453);
    for (int i=0;i<ray_samples;i++) {
        float t=start+(float(i)+jitter)*span/float(ray_samples);
        sum+=aperture_at(eye+ray*t)*exp(-t*.025);
    }
    float phase=.35+.65*pow(max(0.0,dot(ray,sun_direction)),4.0);
    vec3 radiance=sun_colour*strength*phase*sum*span/float(ray_samples);
    if (OUTPUT_IS_SRGB)
        radiance=mix(radiance*12.92,1.055*pow(max(radiance,vec3(0.0)),vec3(1.0/2.4))-.055,greaterThan(radiance,vec3(.0031308)));
    ALBEDO=radiance;
    ALPHA=1.0;
}
