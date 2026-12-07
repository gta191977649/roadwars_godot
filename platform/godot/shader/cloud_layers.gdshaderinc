// World units for the base height, layer thickness and horizontal weather scale.
global uniform bool trackview_clock;
global uniform float trackview_seconds;
uniform vec4 cloud_layer;
uniform vec2 cloud_wind;
uniform float cloud_depth;
uniform int march_steps;
uniform sampler2D weather_noise_map : filter_linear, repeat_enable;

// Two bilinear lattice slices give continuous periodic three-dimensional noise.
float cloud_noise(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f*f*(3.0-2.0*f);
    vec2 uv = (i.xz + vec2(37.0,17.0)*i.y + f.xz + .5)/256.0;
    return mix(textureLod(weather_noise_map,uv,0.0).r,
               textureLod(weather_noise_map,uv+vec2(37.0,17.0)/256.0,0.0).r,f.y);
}
float cloud_field(vec3 p) {
    return .67*cloud_noise(p)+.23*cloud_noise(p*2.07+3.8)+.10*cloud_noise(p*4.21-7.0);
}
float cloud_threshold() { return mix(.77,.32,cloud_layer.x); }
float cloud_opacity(vec3 origin, vec3 direction, float clock) {
    if (cloud_layer.x <= 0.0 || direction.y <= .07) return 0.0;
    vec3 p = origin + direction*max(0.0,(cloud_layer.z+.42*cloud_depth-origin.y)/direction.y);
    p.xz -= clock*cloud_wind;
    return smoothstep(cloud_threshold()-.04,cloud_threshold()+.15,cloud_field(p/cloud_layer.w))
        *cloud_layer.y*smoothstep(.07,.25,direction.y);
}
vec2 cloud_volume(vec3 origin, vec3 ray, vec3 sun, float clock) {
    if (ray.y <= .075 || cloud_layer.x <= 0.0) return vec2(0.0);
    float start = max(0.0,(cloud_layer.z-origin.y)/ray.y);
    float end = (cloud_layer.z+cloud_depth-origin.y)/ray.y;
    if (end <= start) return vec2(0.0);
    float ds = (end-start)/float(march_steps);
    vec3 p = origin+ray*(start+.5*ds);
    p.xz -= clock*cloud_wind;
    float transmittance=1.0, light_sum=0.0;
    for (int i=0;i<march_steps;i++) {
        float h = clamp((p.y-cloud_layer.z)/cloud_depth,0.0,1.0);
        float shape = smoothstep(0.0,.18,h)*(1.0-smoothstep(.43,1.0,h));
        vec3 q=p/cloud_layer.w;
        float density=max(0.0,cloud_field(q)-cloud_threshold()-(1.0-shape)*.29);
        float absorbed=transmittance*(1.0-exp(-density*cloud_layer.y*9.0*ds/cloud_depth));
        float shade=max(0.0,cloud_noise(q+sun*.28)-cloud_threshold());
        light_sum+=absorbed*clamp(.25+.65*h-1.6*shade,0.0,1.0);
        transmittance-=absorbed;
        p+=ray*ds;
    }
    float opacity=1.0-transmittance;
    return vec2(opacity*smoothstep(.075,.26,ray.y),light_sum/max(opacity,.001));
}
