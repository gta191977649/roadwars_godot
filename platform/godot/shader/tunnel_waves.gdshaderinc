float water_irradiance_noise(vec2 p) {
    vec2 cell = floor(p);
    vec2 f = fract(p);
    f = f*f*f*(f*(f*6.0-15.0)+10.0);
    // Exact integer cell keys give neighbouring patches the same corner values.
    vec4 seeds = dot(cell,vec2(19.0,53.0))+vec4(0.0,19.0,53.0,72.0);
    vec4 corners = fract(sin(mod(seeds,TAU))*4375.545);
    return mix(mix(corners.x,corners.y,f.x),mix(corners.z,corners.w,f.x),f.y);
}
float caustic_irradiance(vec2 surface, float seconds) {
    vec2 p = surface*vec2(.32,.44);
    p += .55*sin(p.yx*.83 + seconds*vec2(.16,-.12));
    float broad = water_irradiance_noise(p + seconds*vec2(-.13,.08));
    float ripple = water_irradiance_noise(mat2(vec2(1.26,1.52),vec2(-1.52,1.26))*p
                                       + seconds*vec2(.10,-.12));
    return smoothstep(.22,.84,.76*broad+.24*ripple);
}
#ifdef RW_WATER_UNDERSIDE
// A low swell and two oblique ripples share world-space phase across source triangles.
// Return height and its analytic X/Z gradient; no texture lookup or CPU animation is needed.
vec3 tunnel_surface_swell(vec2 p, float seconds) {
    vec2 d0 = vec2(.9238795,.3826834);
    vec2 d1 = vec2(-.3502074,.9366722);
    vec2 d2 = vec2(.7310553,-.6823183);
    vec3 k = TAU/vec3(19.0,11.3,6.7);
    vec3 phase = vec3(dot(p,d0),dot(p,d1),dot(p,d2))*k
               + seconds*vec3(-.90,-1.17,1.43)+vec3(.0,.8,1.9);
    vec3 amplitude = vec3(.24,.115,.055);
    float height = dot(amplitude,sin(phase));
    vec3 derivative = amplitude*k*cos(phase);
    vec2 slope = d0*derivative.x+d1*derivative.y+d2*derivative.z;
    float group_phase = dot(p,vec2(.019,-.027))-seconds*.13;
    float envelope = .88+.12*sin(group_phase);
    slope = slope*envelope+height*.12*cos(group_phase)*vec2(.019,-.027);
    return vec3(height*envelope,slope);
}
// Adapted from caustic() in the user-supplied underwater shader.
// CC BY-NC-SA 3.0 Unported; attribution and modification details:
// docs/agent/evidence/underwater_shader_reference.md
// Original reference supplied with the snippet: https://www.shadertoy.com/view/MdlXz8
float tunnel_surface_caustic(vec2 hit, float seconds) {
    vec2 uv = mat2(vec2(.094,.034),vec2(-.034,.094))*hit;
    uv += .035*vec2(sin(dot(hit,vec2(.071,.043))+seconds*.13),
                       cos(dot(hit,vec2(-.037,.063))-seconds*.11));
    vec2 p = mod(uv*TAU,TAU)-250.0;
    vec2 flow = p;
    float concentration = 1.0;
    float clock = seconds*.5+23.0;
    for (int n=0;n<5;n++) {
        float t = clock*(1.0-3.5/float(n+1));
        flow = p+vec2(cos(t-flow.x)+sin(t+flow.y),
                       sin(t-flow.y)+cos(t+flow.x));
        vec2 denominator = vec2(sin(flow.x+t),cos(flow.y+t));
        concentration += inversesqrt(max(dot(p/denominator,p/denominator),.0001))/.005;
    }
    concentration = 1.17-pow(concentration/5.0,1.4);
    float lace = clamp(pow(abs(concentration),8.0),0.0,1.0);
    // Fade subpixel filaments instead of letting distant crests shimmer.
    return mix(.12,lace,1.0-smoothstep(.08,.35,length(fwidth(uv))));
}
#endif

// Converging wave crests open and close individual patches of transmitted sun.
float tunnel_wave_focus(vec2 hit, float seconds) {
    vec2 p = hit*.82;
    float primary = dot(p,vec2(.8,.6))-seconds+.36*sin(dot(p,vec2(-.27,.31)));
    float cross_wave = 2.1*dot(p,vec2(-.42,.91))-1.42*seconds;
    float envelope = caustic_irradiance(hit*.38,seconds);
    return smoothstep(.32,.76,.58*envelope+.29*(.5+.5*sin(primary))+.13*(.5+.5*sin(cross_wave)));
}

// Shared spatial phase and aperture for the road and vehicle bounce probes.
float tunnel_road_irradiance(vec3 p, vec2 slope, float seconds) {
    vec2 hit = p.xz+max(8.25-p.y,0.0)*slope;
    float span = smoothstep(-1080.0,-1060.0,hit.x)*(1.0-smoothstep(-701.0,-681.0,hit.x));
    float half_width = mix(10.0,30.0,span);
    span *= 1.0-smoothstep(half_width-2.0,half_width,abs(hit.y-265.0));
    float roof_x = p.x+max(4.0-p.y,0.0)*slope.x;
    float arch = abs(mod(roof_x+996.0,76.0)-38.0);
    float steel = smoothstep(-1040.0,-1034.0,roof_x)*(1.0-smoothstep(-735.0,-729.0,roof_x));
    return caustic_irradiance(hit,seconds)*tunnel_wave_focus(hit,seconds)
           *span*mix(1.0,smoothstep(1.0,2.2,arch),steel);
}

float tunnel_beam_at(vec3 pos, vec2 slope, float seconds) {
    float below = clamp((8.25-pos.y)/14.5,0.0,1.0);
    vec2 hit = pos.xz+(8.25-pos.y)*slope;
    vec2 grid = hit/vec2(15.0,10.0);
    vec2 cell = floor(grid);
    vec2 phase = vec2(dot(cell,vec2(1.73,2.27)),dot(cell,vec2(-1.13,2.81)));
    vec2 centre = .5+.17*sin(phase+seconds*vec2(.10,-.08));
    vec2 radius = (fract(grid)-centre)/mix(.10,.21,below);
    float beam = exp(-dot(radius,radius)*1.7);
    float portal = smoothstep(-1081.0,-1058.0,hit.x)*(1.0-smoothstep(-704.0,-680.0,hit.x));
    float shore = 1.0-smoothstep(20.0,30.0,abs(hit.y-265.0));
    float arch_x = pos.x+max(4.0-pos.y,0.0)*slope.x;
    float arch = abs(mod(arch_x+996.0,76.0)-38.0);
    float central = smoothstep(-1040.0,-1034.0,arch_x)*(1.0-smoothstep(-735.0,-729.0,arch_x));
    float aperture = mix(1.0,smoothstep(.6,2.7,arch),central);
    return beam*tunnel_wave_focus((cell+centre)*vec2(15.0,10.0),seconds)*portal*shore*aperture*mix(1.0,.35,below);
}
