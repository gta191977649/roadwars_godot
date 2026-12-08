shader_type fog;

uniform sampler2D density_noise : filter_linear, repeat_enable;
uniform vec3 puff_colour;
// Age, extinction per world unit, medium, and reserved.
uniform vec4 puff_properties;

float noise3(vec3 p) {
    vec3 cell = floor(p);
    vec3 f = fract(p);
    f = f*f*(3.0-2.0*f);
    vec2 uv = (cell.xz+vec2(37.0,17.0)*cell.y+f.xz+.5)/256.0;
    return mix(textureLod(density_noise,uv,0.0).r,
               textureLod(density_noise,uv+vec2(37.0,17.0)/256.0,0.0).r,f.y);
}

void fog() {
    vec3 q = (WORLD_POSITION-OBJECT_POSITION)/max(SIZE*.5,vec3(.001));
    float edge = max(0.0,1.0-dot(q,q));
    DENSITY = 0.0;
    ALBEDO = puff_colour;
    if (edge > 0.0) {
        vec3 flow = q*1.55+OBJECT_POSITION*.52+vec3(.36,-1.25,.18)*puff_properties.x;
        float eddies = noise3(flow)*.66+noise3(flow*2.42+3.1)*.34;
        float density = edge*smoothstep(.05,.80,edge+(eddies-.5)*1.75);
        DENSITY = density*puff_properties.y;
        ALBEDO *= mix(1.0,.78,density);
    }
}
