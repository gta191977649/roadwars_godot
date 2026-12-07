shader_type spatial;
render_mode unshaded, fog_disabled, depth_draw_never, cull_back, shadows_disabled;

uniform sampler2D scene_colour : hint_screen_texture, repeat_disable, filter_linear_mipmap;
uniform sampler2D scene_depth : hint_depth_texture, repeat_disable, filter_nearest;
uniform sampler2D diffuse_map : repeat_enable, filter_linear;
uniform sampler2D vehicle_finishes : repeat_disable, filter_linear_mipmap_anisotropic;
uniform vec2 finish_tile = vec2(-1.0);
uniform vec2 glass_lens = vec2(0.0);
uniform float coverage_scale = 1.0;
uniform float vertex_alpha_override = -1.0;
uniform float alpha_cutoff = 0.0;

vec2 project_uv(vec3 point, mat4 projection) {
    vec4 clip = projection*vec4(point,1.0);
    return clip.xy/clip.w*.5+.5;
}

float depth_gap(vec3 point, vec2 uv, mat4 inverse_projection) {
    float z = textureLod(scene_depth,uv,0.0).r;
    vec4 surface = inverse_projection*vec4(uv*2.0-1.0,z,1.0);
    return point.z - surface.z/surface.w;
}

float border_fade(vec2 uv) {
    vec2 edge = min(uv,1.0-uv);
    return smoothstep(.005,.075,min(edge.x,edge.y));
}

void fragment() {
    float coverage = texture(diffuse_map,UV).a*(vertex_alpha_override>=0.0 ? vertex_alpha_override : COLOR.a)*coverage_scale;
    if (coverage <= alpha_cutoff) discard;
    vec3 masks = vec3(glass_lens,0.0);
    float paint = 0.0;
    if (finish_tile.x >= 0.0) {
        vec2 art = vec2(UV.x,-UV.y);
        vec2 coord = (finish_tile+clamp(fract(art),vec2(.5/256.0),vec2(255.5/256.0)))*.25;
        masks = textureGrad(vehicle_finishes,coord,dFdx(art)*.25,dFdy(art)*.25).rgb;
        paint = max(0.0,1.0-dot(masks,vec3(1.0)));
    }
    float strength = dot(masks.rg,vec2(.25,.049))+.026*paint;
    vec3 n = normalize(NORMAL);
    float facing = clamp(dot(n,VIEW),0.0,1.0);
    strength *= (.35+.65*pow(1.0-facing,2.0))*coverage;
    strength *= 1.0-smoothstep(36.0,72.0,-VERTEX.z);
    if (strength < .003) discard;

    vec3 ray = reflect(-VIEW,n);
    vec3 origin = VERTEX+n*.045;
    vec2 hit = vec2(0.0);
    float confidence = 0.0;
    float previous = .12;
    bool in_front = false;
    for (int i=0; i<22; i++) {
        float t = .19 + .14*float(i) + .092*float(i*i);
        vec3 point = origin+t*ray;
        if (point.z >= -.10) break;
        vec2 uv = project_uv(point,PROJECTION_MATRIX);
        float border = border_fade(uv);
        if (border <= 0.0) break;
        float gap = depth_gap(point,uv,INV_PROJECTION_MATRIX);
        if (gap <= 0.0 && in_front && t>.43) {
            float lo=previous, hi=t;
            for (int j=0; j<4; j++) {
                float mid=(lo+hi)*.5;
                vec3 p=origin+ray*mid;
                if (depth_gap(p,project_uv(p,PROJECTION_MATRIX),INV_PROJECTION_MATRIX)>0.0) lo=mid;
                else hi=mid;
            }
            vec3 p=origin+ray*hi;
            hit=project_uv(p,PROJECTION_MATRIX);
            float residual=abs(depth_gap(p,hit,INV_PROJECTION_MATRIX));
            confidence=border_fade(hit)*(1.0-smoothstep(.10,.34+.006*t,residual));
            break;
        }
        // A clear depth sample at the far end represents visible sky.
        if (i==21 && textureLod(scene_depth,uv,0.0).r<.000001) {
            hit=uv;
            confidence=.65*border;
        }
        in_front=gap>.012;
        previous=t;
    }
    if (confidence < .01) discard;
    float blur = 1.1*masks.r + 2.25*masks.g + 3.5*paint;
    vec3 reflected = textureLod(scene_colour,hit,blur).rgb;
    ALBEDO = reflected / (1.0+.16*max(max(reflected.r,reflected.g),reflected.b));
    ALPHA = strength*confidence;
}
