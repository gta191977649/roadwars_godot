shader_type spatial;
render_mode unshaded, blend_add, cull_front, depth_draw_never, depth_test_disabled, fog_disabled;

uniform sampler2D scene_depth : hint_depth_texture, filter_nearest, repeat_disable;
uniform float radius;
uniform vec4 source_colour : source_color;
uniform float source_energy;
varying vec3 emitter;

void vertex() {
    emitter = MODELVIEW_MATRIX[3].xyz;
}

void fragment() {
    vec3 ray = normalize(VERTEX);
    float centre = dot(emitter,ray);
    vec3 closest = emitter-ray*centre;
    float d2 = dot(closest,closest);
    float chord = sqrt(max(0.,radius*radius-d2));
    float depth = textureLod(scene_depth,SCREEN_UV,0.).r;
    vec4 hit = INV_PROJECTION_MATRIX * vec4(SCREEN_UV*2.-1.,mix(CLIP_SPACE_FAR,1.,depth),1.);
    float front = max(-centre,-chord);
    float back = min(chord,hit.z/(hit.w*ray.z)-centre);
    // Integral of a softened inverse-square point source over the visible
    // chord. Subtract the boundary value so the volume edge fades to zero.
    float core = .055;
    float h = sqrt(d2+core*core);
    float integral = (atan(back/h)-atan(front/h))/h -
                     (back-front)/(radius*radius+core*core);
    float scatter = core*core*max(integral,0.)*step(front,back)*step(d2,radius*radius);
    ALBEDO = source_colour.rgb;
    ALPHA = min(.55,source_energy*.95*scatter);
}
