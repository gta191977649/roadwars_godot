// Host-authored coverage in the unchanged, top-down 256-pixel vehicle artwork.
// Shared by the lit surface, structural PBR and opaque glazing.
uniform sampler2D vehicle_finishes : filter_linear_mipmap_anisotropic, repeat_disable;
uniform vec2 finish_tile = vec2(-1.0);
uniform vec4 finish_metal_a = vec4(0.0);
uniform vec4 finish_metal_b = vec4(0.0);
uniform float vehicle_directional_specular = 1.0;
uniform bool vehicle_paint_garage = false;
uniform float vehicle_paint_highlight_gain = 1.0;
uniform float vehicle_paint_coat_roughness = .18;
uniform bool vehicle_damage_enabled = false;
uniform sampler2D vehicle_undamaged_paint : source_color, filter_linear, repeat_enable;

// Compare against this exact livery, not brightness: white stripes are not bare metal.
// Current paint updates already contain collision, replay, repaint and repair results.
vec2 vehicle_damage_finish(vec2 uv, vec3 current_paint) {
    if (!vehicle_damage_enabled) return vec2(0.0);
    vec3 original = texture(vehicle_undamaged_paint,uv).rgb;
    vec3 difference = abs(current_paint-original);
    float coverage = smoothstep(.004,.04,max(difference.r,max(difference.g,difference.b)));
    float exposed = smoothstep(.025,.15,dot(current_paint,vec3(.2126,.7152,.0722)));
    return vec2(coverage,exposed);
}

float vehicle_region(vec2 pixel, vec2 footprint, vec4 bounds) {
    if (bounds.z <= bounds.x || bounds.w <= bounds.y) return 0.0;
    vec2 coverage = smoothstep(bounds.xy-footprint,bounds.xy+footprint,pixel)
                  * (1.0-smoothstep(bounds.zw-footprint,bounds.zw+footprint,pixel));
    return coverage.x*coverage.y;
}

// Glass, lamp lens, matte trim, exposed metal. The remainder is painted enamel.
vec4 vehicle_body_finish(vec2 uv) {
    vec2 art = vec2(uv.x,-uv.y);
    vec2 tile_uv = (finish_tile+clamp(fract(art),vec2(.5/256.0),vec2(255.5/256.0)))*.25;
    vec3 masks = textureGrad(vehicle_finishes,tile_uv,dFdx(art)*.25,dFdy(art)*.25).rgb;
    masks /= max(1.0,dot(masks,vec3(1.0)));
    vec2 pixel = fract(art)*256.0;
    vec2 footprint = max(fwidth(art)*256.0,vec2(.65));
    float metal = max(vehicle_region(pixel,footprint,finish_metal_a),
                      vehicle_region(pixel,footprint,finish_metal_b));
    metal *= max(0.0,1.0-dot(masks,vec3(1.0)));
    return vec4(masks,metal);
}

// Twelve authored faces on a 54-pixel pitch. The outer ring and tread stay rubber.
float vehicle_wheel_rim(vec2 uv) {
    vec2 pixel = fract(vec2(uv.x,-uv.y))*256.0;
    vec2 hub = mod(pixel,vec2(54.0))-vec2(27.0);
    float face = (1.0-step(216.0,pixel.x))*(1.0-step(162.0,pixel.y));
    float width = max(length(fwidth(uv)*256.0),.65);
    return (1.0-smoothstep(16.5-width,16.5+width,length(hub)))*face;
}
