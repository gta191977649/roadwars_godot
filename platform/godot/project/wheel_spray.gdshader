shader_type spatial;
render_mode unshaded, cull_disabled, depth_draw_never;
uniform float race_seconds;
varying float droplet_alpha;
varying float mist;
void vertex() {
    float age = race_seconds-INSTANCE_CUSTOM.w;
    float life = clamp(age/.58,0.0,1.0);
    vec3 pos = MODEL_MATRIX[3].xyz+INSTANCE_CUSTOM.xyz*age;
    pos.y -= 6.5*age*age;
    mist = step(1.5,length(MODEL_MATRIX[0].xyz));
    float width = .013+.016*fract(INSTANCE_CUSTOM.x*13.1);
    width = mix(width,.11+.19*life,mist);
    vec4 centre = VIEW_MATRIX*vec4(pos,1.0);
    centre.xy += VERTEX.xy*vec2(width,width*mix(1.45+life,.58,mist))*(1.0-.55*life);
    POSITION = PROJECTION_MATRIX*centre;
    droplet_alpha = step(0.0,age)*(1.0-smoothstep(.55,1.0,life));
}
void fragment() {
    vec2 p = UV*2.0-1.0;
    ALBEDO = mix(vec3(.36,.59,.61),vec3(.81,.89,.84),1.0-smoothstep(.0,.8,length(p+vec2(.2,.3))));
    float scatter = 1.0-smoothstep(.02,1.0,dot(p,p));
    float vapour = scatter*scatter*(.74+.26*sin(p.x*9.0+sin(p.y*11.0)));
    ALPHA = mix(scatter*.58,vapour*.38,mist)*droplet_alpha;
}
