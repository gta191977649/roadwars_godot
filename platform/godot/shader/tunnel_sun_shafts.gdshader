shader_type spatial;
render_mode unshaded, blend_add, cull_front, depth_draw_never, depth_test_disabled, fog_disabled;

uniform sampler2D opaque_depth : hint_depth_texture, repeat_disable, filter_nearest;
uniform vec3 half_size;
uniform vec3 sun_direction;
uniform float intensity;
uniform float water_seconds;
varying vec3 exit_world;

#include "tunnel_waves.gdshaderinc"

void vertex() {
    exit_world = (MODEL_MATRIX * vec4(VERTEX,1.0)).xyz;
}

void fragment() {
    vec3 eye = CAMERA_POSITION_WORLD;
    vec3 ray = normalize(exit_world-eye);
    vec3 local_eye = eye-MODEL_MATRIX[3].xyz;
    vec3 inverse_ray = mix(vec3(-1.0),vec3(1.0),step(vec3(0.0),ray))/max(abs(ray),vec3(.00001));
    vec3 near_box = (-half_size-local_eye)*inverse_ray;
    vec3 far_box = (half_size-local_eye)*inverse_ray;
    vec3 entry = min(near_box,far_box);
    float start = max(0.0,max(entry.x,max(entry.y,entry.z)));

    float depth = textureLod(opaque_depth,SCREEN_UV,0.0).r;
    // Reverse-Z depth maps near to 1. Compatibility uses -1 at the far plane.
    vec3 ndc = vec3(SCREEN_UV*2.0-1.0,mix(CLIP_SPACE_FAR,1.0,depth));
    vec4 opaque = INV_PROJECTION_MATRIX*vec4(ndc,1.0);
    float stop = min(length(exit_world-eye),length(opaque.xyz)/max(abs(opaque.w),.00001));
    float span = min(stop-start,48.0);
    if (span <= 0.0) discard;

    // At each depth the shaft opens out beneath a drifting patch on the surface.
    vec2 sun_xz = .75*sun_direction.xz;
    vec2 slope = sun_xz*inversesqrt(max(.1,1.0-dot(sun_xz,sun_xz)));
    float light_sum = 0.0;
    for (int i=0; i<12; ++i) {
        float t = start+(float(i)+.5)*span/12.0;
        vec3 pos = eye+t*ray;
        light_sum += tunnel_beam_at(pos,slope,water_seconds)*exp(-t*.026);
    }
    float glow = 1.0-exp(-light_sum*span/12.0*.19);
    ALBEDO = vec3(.26,.68,.82);
    ALPHA = clamp(glow*intensity,0.0,.64);
}
