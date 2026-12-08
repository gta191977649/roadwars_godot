shader_type spatial;
render_mode
#ifdef RW_TREE_SHADER
    cull_disabled
#else
    cull_back
#endif
#ifdef RW_CHROME
    ,unshaded,fog_disabled
#else
#ifdef RW_UNSHADED
    ,unshaded
#else
#ifdef RW_ENHANCED
    ,diffuse_burley,specular_schlick_ggx
#else
    ,vertex_lighting,diffuse_lambert,specular_disabled
#endif
#endif
#endif
#ifdef RW_GLASS_ROOF
    ,depth_prepass_alpha
#else
#ifdef RW_DEPTH_WRITE
    ,depth_draw_always
#else
    ,depth_draw_never
#endif
#endif
#ifdef RW_NO_DEPTH_TEST
    ,depth_test_disabled
#endif
#ifndef RW_ENHANCED
#ifndef RW_FOG
#ifndef RW_CHROME
    ,fog_disabled
#endif
#endif
#endif
#ifdef RW_ADDITIVE
    ,blend_add
#endif
;

uniform sampler2D diffuse_map : source_color, filter_linear, repeat_enable;
#ifdef RW_GLASS_ROOF
uniform sampler2D station_background : hint_screen_texture, filter_linear_mipmap, repeat_disable;
uniform float station_pane_opacity = .72;
uniform float station_frost = 1.0;
#endif
uniform vec4 tint : source_color = vec4(1.0);
uniform vec4 original_vertex_override = vec4(0.0, 0.0, 0.0, -1.0);
#ifdef RW_SHOWROOM_METAL
uniform sampler2D showroom_normal_map : repeat_enable, filter_linear_mipmap_anisotropic;
uniform sampler2D showroom_orm_map : repeat_enable, filter_linear_mipmap_anisotropic;
uniform float showroom_detail_strength = .8;
#endif
#ifdef RW_TREE_SHADER
// Host-authored foliage response; the original atlas and vertex colours stay intact.
global uniform float foliage_seconds;
#ifdef RW_FOLIAGE_CACTUS
uniform vec2 foliage_response = vec2(.08, .12);
#else
#ifdef RW_FOLIAGE_PALM
uniform vec2 foliage_response = vec2(.85, 1.0);
#else
uniform vec2 foliage_response = vec2(.68, .75);
#endif
#endif
varying float foliage_height;
varying float foliage_transmission;
#endif
#ifdef RW_CHROME
// Raw encoded RGB is intentional: D3D7 ADD operates before gamma conversion.
uniform sampler2D chrome_map : filter_linear, repeat_enable;
uniform sampler2D chrome_base_map : filter_linear, repeat_enable;
uniform vec4 chrome_material_color = vec4(1.0);
uniform vec3 chrome_light_direction;
uniform float chrome_ambient;
uniform vec3 chrome_fog_color;
varying vec2 chrome_uv;
varying vec4 chrome_diffuse;
#endif
#ifdef RW_FOG
uniform vec3 original_fog_color : source_color;
uniform float original_fog_start;
uniform float original_fog_end;
varying float original_fog_amount;
#endif

#include "billboard_basis.gdshaderinc"

#ifdef RW_TUNNEL_HALO
#ifndef RW_ENHANCED
#include "track_cover.gdshaderinc"
#endif
varying vec3 tunnel_halo_position;
#endif

#ifdef RW_ENHANCED
#include "cloud_layers.gdshaderinc"
#include "station_daylight.gdshaderinc"
uniform vec3 weather_sun;
uniform float cloud_shadow_strength;
#ifdef RW_TUNNEL_DAYLIGHT
varying float tunnel_daylight;
#endif
#ifdef RW_WATER
uniform float water_seconds;
uniform int water_detail = 1;
uniform vec4 water_response;
#endif
#ifdef RW_TUNNEL_CAR
global uniform vec3 tunnel_beam_source;
global uniform float tunnel_beam_seconds;
uniform float tunnel_road_bounce_strength = 1.0;
varying vec3 tunnel_road_bounce;
#include "tunnel_waves.gdshaderinc"
#endif
#ifdef RW_TUNNEL_CAUSTICS
#ifndef RW_WATER
uniform float water_seconds;
#endif
varying float transmitted_caustic;

// Sample a moving irradiance field in metres on the water plane. Smooth
// interpolation keeps the broad patches attached to the track as the camera moves.
#include "tunnel_waves.gdshaderinc"
#endif
#include "track_cover.gdshaderinc"
uniform vec4 indoor_ambient : source_color;
#ifdef RW_TUNNEL_CAR
vec3 road_bounce_at(vec3 p, vec3 normal_world) {
    if (tunnel_beam_source.z <= 0.0 || !has_cover || p.y >= 8.25 || p.y <= -7.0
            || abs(p.z-265.0)>=32.0 || abs(p.x+880.5)>=201.0) return vec3(0.0);
    vec2 uv = (p.xz-cover_bounds.xy)*cover_bounds.zw;
    if (any(lessThan(uv,vec2(0.0))) || any(greaterThanEqual(uv,vec2(1.0)))) return vec3(0.0);
    vec4 column = textureLod(cover_map,uv,0.0);
    if (column.b < .2 || p.y < column.r-.15 || p.y > column.g) return vec3(0.0);
    float height = max(.30,p.y-column.a);
    vec2 horizontal = .75*tunnel_beam_source.xy;
    vec2 slope = horizontal*inversesqrt(max(.1,1.0-dot(horizontal,horizontal)));
    float incident = 0.0;
    for (int i=0;i<4;i++) {
        vec2 offset = vec2(float(i%2)*2.0-1.0,float(i/2)*2.0-1.0)*1.15;
        vec3 incoming = vec3(offset.x,-height,offset.y);
        float distance2 = dot(incoming,incoming);
        float inverse_distance = inversesqrt(distance2);
        // Receiver cosine, ground cosine and inverse-square falloff over a road patch.
        // Diffuse bounce is evaluated per vertex, with no extra lights or render pass.
        float transport = max(dot(normal_world,incoming*inverse_distance),0.0)
                        * height*inverse_distance/distance2;
        incident += transport*tunnel_road_irradiance(vec3(p.x+offset.x,column.a,p.z+offset.y),
                                                    slope,tunnel_beam_seconds);
    }
    return vec3(.20,.40,.46)*min(.65,incident*(2.3/PI))
           *tunnel_beam_source.z*tunnel_road_bounce_strength;
}
#endif
#ifdef RW_PROFILE
uniform sampler2D relief_meso : hint_normal, repeat_enable, filter_linear_mipmap_anisotropic;
uniform sampler2D relief_micro : hint_normal, repeat_enable, filter_linear_mipmap_anisotropic;
uniform bool relief_active;
uniform bool relief_planar;
uniform vec4 relief_layers; // meso/micro repeats per unit, then slope multipliers
uniform vec4 relief_finish; // roughness, metallic, dielectric specular, specular AA
uniform vec2 relief_fade;
varying float profile_f0;

vec3 detail_layer(sampler2D normal_texture, vec2 uv, float strength) {
    vec2 xy = texture(normal_texture,uv).rg*2.0-1.0;
    return normalize(vec3(xy*strength,sqrt(max(1.0-dot(xy,xy),.0001))));
}

vec3 reorient_detail(vec3 base, vec3 detail) {
    vec3 t = base+vec3(0,0,1);
    vec3 u = detail*vec3(-1,-1,1);
    return normalize(t*dot(t,u)/t.z-u);
}
#endif
#ifdef RW_VEHICLE_FINISH
#include "vehicle_finish.gdshaderinc"
#include "vehicle_structure.gdshaderinc"
vec3 vehicle_recess_detail(vec2 uv) {
    vec2 texel = 1.0/vec2(textureSize(diffuse_map,0));
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    vec3 luma = vec3(.2126,.7152,.0722);
    float left = smoothstep(.008,.09,dot(textureGrad(diffuse_map,uv-vec2(texel.x,0),dx,dy).rgb,luma));
    float right = smoothstep(.008,.09,dot(textureGrad(diffuse_map,uv+vec2(texel.x,0),dx,dy).rgb,luma));
    float top = smoothstep(.008,.09,dot(textureGrad(diffuse_map,uv-vec2(0,texel.y),dx,dy).rgb,luma));
    float bottom = smoothstep(.008,.09,dot(textureGrad(diffuse_map,uv+vec2(0,texel.y),dx,dy).rgb,luma));
    float fade = 1.0-smoothstep(.8,2.5,length(fwidth(uv)/texel));
    return normalize(vec3(vec2(left-right,bottom-top)*.5*fade,1.0));
}
#endif
#ifdef RW_VEHICLE_FINISH
varying float finish_f0;
varying float finish_coat;
varying float finish_coat_roughness;
varying float finish_metallic;
varying float finish_paint;
varying vec3 finish_coat_normal;
#endif
#ifdef RW_WHEEL_ATLAS
uniform float wheel_shine_strength : hint_range(0.0, .3) = .14;
#endif
#ifdef RW_ROAD
// Independent pigment and wear masks. All samples are linear scalar values.
uniform sampler2D ground_layers : filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D tire_contacts : filter_nearest, repeat_disable;
uniform vec4 ground_blend;
uniform vec3 ground_finish;
uniform vec4 ground_grime_patch;
uniform vec3 ground_wear_tint;
uniform vec3 ground_edge_tint;
#ifdef RW_COURSE
uniform sampler2D ground_course_cells : filter_nearest, repeat_disable;
uniform sampler2D ground_course_lines : filter_nearest, repeat_disable;
uniform vec4 ground_course_bounds;
// Wheel spacing from center, softness, maximum worn half-width, broad traffic fraction.
uniform vec4 ground_path_shape;

vec3 course_distance(vec3 position) {
    vec2 uv = (position.xz-ground_course_bounds.xy)*ground_course_bounds.zw;
    vec3 result = vec3(10000.0, 0.0, 0.0);
    if (ground_course_bounds.z<=0.0 || any(lessThan(uv,vec2(0.0))) || any(greaterThanEqual(uv,vec2(1.0))))
        return result;
    ivec4 ids = ivec4(textureLod(ground_course_cells,uv,0.0)+0.5)-1;
    for (int j=0;j<4;j++) {
        if (ids[j]<0) break;
        vec4 a=texelFetch(ground_course_lines,ivec2(0,ids[j]),0);
        vec4 b=texelFetch(ground_course_lines,ivec2(1,ids[j]),0);
        vec2 axis=b.xz-a.xz;
        float t=clamp(dot(position.xz-a.xz,axis)/dot(axis,axis),0.0,1.0);
        vec3 line=mix(a.xyz,b.xyz,t);
        vec2 delta=position.xz-line.xz;
        float dist=length(delta);
        float height_error=abs(position.y-line.y);
        if (dist>=result.x || height_error>=3.5) continue;
        vec2 widths=vec2(a.w,b.w);
        if (dot(delta,vec2(-axis.y,axis.x))>0.0)
            widths=texelFetch(ground_course_lines,ivec2(2,ids[j]),0).rg;
        result=vec3(dist,min(ground_path_shape.z,mix(widths.x,widths.y,t)),1.0-smoothstep(1.5,3.5,height_error));
    }
    return result;
}
#endif
#endif
uniform bool interior_lit;
uniform sampler2D interior_grid : filter_nearest, repeat_disable;
uniform sampler2D interior_probes : filter_linear, repeat_disable;
uniform sampler2D interior_live : filter_nearest, repeat_disable;
uniform vec4 interior_bounds;

vec3 interior_irradiance(vec3 p, vec3 n) {
    vec2 lookup=(p.xz-interior_bounds.xy)*interior_bounds.zw;
    if (any(lessThan(lookup,vec2(0.0))) || any(greaterThanEqual(lookup,vec2(1.0)))) return vec3(0.0);
    ivec4 ids=ivec4(textureLod(interior_grid,lookup,0.0)+.5)-1;
    vec2 size=vec2(textureSize(interior_probes,0));
    vec3 result=vec3(0.0), ambient=vec3(0.0);
    float ambient_weight=0.0;
    for (int j=0;j<4;j++) {
        int id=ids[j];
        if (id<0) continue;
        ivec2 tile=ivec2((id%16)*25,(id/16)*6);
        vec4 lamp=texelFetch(interior_probes,tile,0);
        vec3 delta=lamp.xyz-p;
        float d2=dot(delta,delta);
        if (d2>=lamp.w*lamp.w) continue;
        vec4 power=texelFetch(interior_probes,tile+ivec2(1,0),0);
        vec3 q=clamp(vec3(2.0)-delta*(2.0/lamp.w),vec3(0.0),vec3(4.0));
        float sy=floor(q.y);
        vec2 uv=vec2(tile)+vec2(.5+q.x+5.0*sy,1.5+q.z);
        vec4 field=mix(textureLod(interior_probes,uv/size,0.0),
                       textureLod(interior_probes,(uv+vec2(sy<4.0?5.0:0.0,0.0))/size,0.0),fract(q.y));
        vec4 aim=texelFetch(interior_probes,tile+ivec2(2,0),0);
        float edge=max(0.0,1.0-pow(d2/(lamp.w*lamp.w),2.0));
        if (aim.w<-.5) {
            // Interpolate ambient volume samples, never add them as point lights.
            // They have no direct component, highlight or shadow of their own.
            float gain=1.0;
#ifdef RW_SERVICE_CAR
            gain=.18;
#endif
            ambient+=gain*field.rgb*edge;
            ambient_weight+=edge;
            continue;
        }
        float cone=clamp((-dot(aim.xyz,delta)*inversesqrt(max(.001,d2))-aim.w)/(1.0-aim.w),0.0,1.0);
        float live=texelFetch(interior_live,ivec2(id%256,id/256),0).r;
        result+=field.rgb*edge + power.rgb*(power.w*cone*edge*edge*field.a*(1.0-live)
            *max(dot(n,delta*inversesqrt(max(.001,d2))),0.0)/max(1.0,d2));
    }
    result+=ambient/max(1.0,ambient_weight)*roof_cover(p);
    return result;
}
global uniform float water_mirror_height;
varying vec3 world_position;
varying float shelter;
varying float cloud_light;

#endif
void vertex() {
#ifdef RW_TUNNEL_HALO
    tunnel_halo_position=(MODEL_MATRIX*vec4(VERTEX,1.0)).xyz;
#endif
#ifdef RW_ENHANCED
    world_position=(MODEL_MATRIX*vec4(VERTEX,1.0)).xyz;
#ifdef RW_WATER_UNDERSIDE
    vec3 swell = tunnel_surface_swell(world_position.xz,water_seconds);
    vec2 shore_gradient = (MODEL_NORMAL_MATRIX*vec3(CUSTOM0.y,0.0,CUSTOM0.z)).xz;
    vec2 swell_gradient = swell.yz*CUSTOM0.x+swell.x*shore_gradient;
    VERTEX += inverse(mat3(MODEL_MATRIX))*vec3(0.0,swell.x*CUSTOM0.x,0.0);
    vec3 base_normal = normalize(MODEL_NORMAL_MATRIX*NORMAL);
    base_normal += vec3(swell_gradient.x,0.0,swell_gradient.y)*(-base_normal.y);
    NORMAL = normalize(transpose(mat3(MODEL_MATRIX))*base_normal);
    world_position=(MODEL_MATRIX*vec4(VERTEX,1.0)).xyz;
#endif
    cloud_light = 1.0;
    if (cloud_shadow_strength > 0.0)
        cloud_light -= cloud_shadow_strength * cloud_opacity((MODEL_MATRIX * vec4(VERTEX,1.0)).xyz, weather_sun, trackview_clock ? trackview_seconds : TIME);
#endif
#ifdef RW_BILLBOARD_Y
    vec3 right = -billboard_camera_right(INV_VIEW_MATRIX);
    vec3 up = vec3(0.0, 1.0, 0.0);
    vec3 back = cross(right, up);
    vec3 scale = vec3(length(MODEL_MATRIX[0].xyz), length(MODEL_MATRIX[1].xyz),
                      length(MODEL_MATRIX[2].xyz));
    // 004dce9b: original heading + 180. Local Z was reflected on mesh upload.
    // Both X/Z flips preserve original atlas handedness and clockwise front faces.
    MODELVIEW_MATRIX = VIEW_MATRIX * mat4(vec4(right * scale.x, 0.0),
        vec4(up * scale.y, 0.0), vec4(back * scale.z, 0.0), MODEL_MATRIX[3]);
    MODELVIEW_NORMAL_MATRIX = transpose(inverse(mat3(MODELVIEW_MATRIX)));
#endif
#ifdef RW_TREE_SHADER
    foliage_height = UV2.x;
    float weight = UV2.x * UV2.x;
    vec3 origin = MODEL_MATRIX[3].xyz;
    float phase = dot(origin.xz, vec2(.73, .49));
    float gust = .65*sin(foliage_seconds*1.15 + phase)
               + .35*sin(foliage_seconds*.61 + phase*1.79);
    // Express a world-space breeze in the actual card/mesh frame used by this pass.
    mat3 frame = mat3(INV_VIEW_MATRIX * MODELVIEW_MATRIX);
    vec3 breeze = normalize(inverse(frame) * vec3(.85, 0.0, .53));
#ifdef RW_BILLBOARD_Y
    breeze.z = 0.0;
#endif
    float amplitude = min(.018*UV2.y, .18)*foliage_response.y;
    VERTEX += breeze * amplitude * weight * gust;
#ifndef RW_BILLBOARD_Y
    float flutter = sin(foliage_seconds*3.7 + dot(world_position,vec3(1.7,.8,.9)));
    VERTEX += NORMAL * (.008*foliage_response.y*weight*flutter);
#endif
    world_position = (INV_VIEW_MATRIX * MODELVIEW_MATRIX * vec4(VERTEX,1.0)).xyz;
#endif
#ifdef RW_FOG
    float depth = -(MODELVIEW_MATRIX * vec4(VERTEX, 1.0)).z;
    original_fog_amount = clamp((depth - original_fog_start) /
        (original_fog_end - original_fog_start), 0.0, 1.0);
#endif
#ifdef RW_CHROME
    // CUSTOM0 retains raw normals; Godot's packed NORMAL stream loses their length.
    // 004d5425 uses world/view upper3x3, not inverse transpose or normalization.
    vec3 chrome_normal = mat3(MODELVIEW_MATRIX) * CUSTOM0.xyz;
    chrome_uv = vec2((chrome_normal.x + 1.0) * 0.5, (1.0 - chrome_normal.y) * 0.5);
#ifdef RW_UNSHADED
    chrome_diffuse = original_vertex_override.a >= 0.0 ? original_vertex_override : COLOR;
#else
    vec3 lit_normal = MODEL_NORMAL_MATRIX * CUSTOM0.xyz;
    float diffuse = max(dot(lit_normal, -chrome_light_direction), 0.0);
    chrome_diffuse = vec4(clamp(chrome_material_color.rgb * (chrome_ambient + diffuse),
                               vec3(0.0), vec3(1.0)), chrome_material_color.a);
#endif
#endif
#ifdef RW_TUNNEL_CAR
    tunnel_road_bounce = road_bounce_at(world_position,normalize(MODEL_NORMAL_MATRIX*NORMAL))*cloud_light;
#endif
}

vec3 decode_color(vec3 color) {
    return mix(color / 12.92, pow((color + 0.055) / 1.055, vec3(2.4)),
               step(vec3(0.04045), color));
}
#ifdef RW_ROOM_SURFACE
// Original diffuse art stays unchanged. Only the material response is classified.
uniform int room_material_kind;
float room_height(vec2 uv) {
    return log(1.0+16.0*dot(texture(diffuse_map,uv).rgb,vec3(.213,.715,.072)));
}
#endif
void fragment() {
#ifdef RW_ENHANCED
    if (CAMERA_VISIBLE_LAYERS == 1u && world_position.y < water_mirror_height-.10) discard;
#endif
#ifdef RW_HIDE_HALO
    discard;
#endif
#ifdef RW_TUNNEL_HALO
    if (roof_cover(tunnel_halo_position)>.5) discard;
#endif
#ifdef RW_WATER_UNDERSIDE
    // Replace the enlarged painted tile with a continuous world-space water field.
    vec4 color = vec4(.16,.37,.48,1.0)*tint;
#else
    vec4 color = texture(diffuse_map, UV) * tint;
#endif
    vec4 original_color = original_vertex_override.a >= 0.0 ? original_vertex_override : COLOR;
    vec3 baked_color = decode_color(original_color.rgb);
#ifdef RW_ENHANCED
    // Lift baked shade in linear space without changing the hue of the artist's tint.
    float baked_luminance = dot(baked_color, vec3(0.2126, 0.7152, 0.0722));
    float shade_lift = mix(1.0, inversesqrt(max(baked_luminance, 0.04)), 0.45);
    baked_color = min(baked_color * shade_lift, vec3(1.0));
#endif
#ifdef RW_ROOM_SURFACE
    // Lift the old low-exposure workshop art into the range of the live lamps.
    color.rgb = pow(max(color.rgb,vec3(0.0)),vec3(.84));
#ifdef RW_DISPLAY_RECESS
    // The two center atlas panels contain a painted spotlight. Compress that
    // variation into the albedo of matte steel before the live lights shade it.
    vec2 panel_uv = fract(UV);
    vec2 inset = min(panel_uv - vec2(.276,.16), vec2(.722,.837) - panel_uv);
    float recess = smoothstep(0.,.008,min(inset.x,inset.y));
    float grain = dot(color.rgb,vec3(.213,.715,.072));
    vec3 panel = vec3(.021,.023,.026) * (.72 + .50 * grain / (grain + .065));
    color.rgb = mix(color.rgb,panel*tint.rgb,.72*recess);
#endif
#endif
#ifdef RW_ROOM_DAYLIGHT
    // Daylight comes from the original sky behind the grille. Preserve its painted
    // cloud contrast and lift bright colour into the HDR range before bloom.
    float sky_peak = max(color.r, max(color.g, color.b));
    vec3 sky_pigment = mix(color.rgb, vec3(sky_peak), .055 * smoothstep(.08,.65,sky_peak));
    color.rgb = sky_pigment * (1.5 + .18*smoothstep(.08,.55,sky_peak))
              * mix(vec3(1.0), baked_color, .30);
#else
    color.rgb *= baked_color;
#endif
#ifdef RW_RESULTS_INTERIOR
    color.rgb *= .73;
#endif
    color.a *= original_color.a;
#ifdef RW_CHROME
    // Single-pass stage1 ADD follows stage0 texture * Gouraud diffuse.
    vec3 encoded = clamp(texture(chrome_base_map, UV).rgb * chrome_diffuse.rgb +
                         texture(chrome_map, chrome_uv).rgb, vec3(0.0), vec3(1.0));
    color.a = texture(chrome_base_map, UV).a * chrome_diffuse.a;
#ifdef RW_FOG
    encoded = mix(encoded, chrome_fog_color, original_fog_amount);
#endif
    color.rgb = decode_color(encoded);
#endif
#ifdef RW_OPAQUE_ALPHA_ONLY
    if (color.a < 0.99999) discard;
#else
    if (color.a <= 0.0) discard;
#endif
    ALBEDO = color.rgb;
#ifdef RW_VEHICLE_FINISH
    finish_coat_normal = NORMAL;
#endif
#ifdef RW_ENHANCED
#ifndef RW_GARAGE
    shelter=roof_cover(world_position);
    shelter*=1.0-station_daylight(world_position);
    IRRADIANCE=vec4(indoor_ambient.rgb,shelter);
    RADIANCE=vec4(indoor_ambient.rgb*.065,shelter);
#endif
#endif
#ifdef RW_ENHANCED
    ROUGHNESS = 0.85;
    SPECULAR = 0.2;
#ifdef RW_WATER
    // Evaluate slopes in metres so adjacent meshes and mirrored UV seams share a phase.
    vec2 water_coord = world_position.xz * water_response.x;
    float elapsed = water_seconds * water_response.w;
    float distance_fade = 1.0 - smoothstep(30.0, 180.0, length(VERTEX));
    vec2 wave_dir = vec2(.8, .6);
    float phase = dot(water_coord, wave_dir) - elapsed;
#ifdef RW_CASCADE
    // The foam bands on these sloped faces travel downhill.
    phase = world_position.y * water_response.x + elapsed
          + 1.8*sin(dot(water_coord,vec2(.41,.36))) + .65*sin(dot(water_coord,vec2(-.23,.76)));
#endif
    vec2 slope = wave_dir * cos(phase + .36*sin(dot(water_coord,vec2(-.27,.31))));
    if (water_detail >= 1) {
        vec2 cross_dir = vec2(-.42,.91);
        float cross_phase = 2.1*dot(water_coord,cross_dir) - 1.42*elapsed;
        slope += .48*cross_dir*cos(cross_phase)*distance_fade;
    }
    if (water_detail >= 2) {
        float fine = dot(water_coord,vec2(3.2,-2.7)) + 1.8*elapsed;
        slope += vec2(.18,-.15)*cos(fine)*(1.0-smoothstep(.35,2.2,fwidth(fine)));
    }
    float slope_gain = water_response.y;
#ifdef RW_WATER_UNDERSIDE
    // Unequal, warped wave directions avoid a crossed-sine checkerboard.
    vec2 fluid = world_position.xz*.31;
    fluid += .7*vec2(sin(dot(fluid,vec2(.37,.51))-elapsed*.21),
                       cos(dot(fluid,vec2(-.43,.29))+elapsed*.17));
    slope = vec2(.93,.37)*cos(dot(fluid,vec2(.93,.37))-elapsed*.63)
          + .38*vec2(-.28,.96)*sin(dot(fluid,vec2(-.39,1.34))+elapsed*.47);
    slope_gain *= 2.1;
#endif
    vec3 offset = mat3(VIEW_MATRIX)*vec3(slope.x,0.0,slope.y);
    NORMAL = normalize(NORMAL + (offset-NORMAL*dot(NORMAL,offset))*slope_gain*distance_fade);
    ROUGHNESS = mix(.52,water_response.z,distance_fade);
    SPECULAR = .35;
#ifdef RW_WATER_UNDERSIDE
    ROUGHNESS = mix(.46,.27,distance_fade);
    RADIANCE = vec4(color.rgb*.5, .86);
#endif
#ifdef RW_CASCADE
    ALBEDO *= 1.0 + .055*distance_fade*cos(phase);
#endif
#endif
#ifdef RW_LEAF
    ROUGHNESS=0.88;
    BACKLIGHT=0.24*ALBEDO;
#endif
#ifdef RW_TREE_SHADER
    ROUGHNESS = .9;
    SPECULAR = .12;
    BACKLIGHT = vec3(0.0); // Transmission is evaluated once in the custom light function.
    NORMAL = FRONT_FACING ? NORMAL : -NORMAL;
    // Whole-tree sprites include opaque trunks. Prefer green pigment and canopy height;
    // retain a small response in pale/snow-covered crowns without lighting the root.
    float green = smoothstep(-.02,.12,color.g-max(color.r*.85,color.b*.9));
    foliage_transmission = foliage_response.x * smoothstep(.18,.58,foliage_height)
                         * mix(.18,1.0,green);
#ifdef RW_FOLIAGE_ATLAS
    foliage_transmission *= (1.0-step(.73,UV.x))*step(.24,UV.y);
#endif
#endif
#ifdef RW_PAINT
    // Pigmented base below a smooth dielectric clearcoat, without changing the livery.
    float paint_environment = 1.0;
    finish_coat_normal = NORMAL;
    ROUGHNESS = .30;
    SPECULAR = .46;
    CLEARCOAT = .72;
    CLEARCOAT_ROUGHNESS = .18;
#ifdef RW_BODY_ATLAS
    vec4 masks = vehicle_body_finish(UV);
    // Glazing is drawn by a separate opaque black material on this same mesh.
    // Opaque paint/trim retain their depth, shadow and sorting behavior.
    if (masks.r >= .5) discard;
    float enamel = max(0.0,1.0-dot(masks,vec4(1.0)));
    ROUGHNESS = .30*enamel + dot(masks,vec4(.13,.24,.81,.19));
    SPECULAR = .46*enamel + dot(masks,vec4(.50,.44,.19,.50));
    METALLIC = .96*masks.a;
    // Keep window pigment dark; reflection, rather than diffuse, describes the pane.
    ALBEDO *= mix(1.0,.38,masks.r);
    CLEARCOAT *= enamel;
    vec2 damage_finish = vehicle_damage_finish(UV,texture(diffuse_map,UV).rgb);
    float wear = damage_finish.x*max(0.0,1.0-dot(masks.rgb,vec3(1.0)));
    ROUGHNESS = mix(ROUGHNESS,mix(.78,.46,damage_finish.y),wear);
    METALLIC = mix(METALLIC,.82*damage_finish.y,wear);
    SPECULAR = mix(SPECULAR,.45,wear);
    CLEARCOAT *= 1.0-wear;
    paint_environment = enamel*(1.0-wear);
    if (vehicle_structure_enabled) {
        float kind = wear>.5 ? (damage_finish.y>.5 ? 5.0 : 11.0)
            : (masks.a>.5 ? 3.0 : (masks.b>.5 ? 7.0 : (masks.g>.5 ? 10.0 : 0.0)));
        vec2 art = vec2(UV.x,-UV.y);
        vec2 detail_uv = art*(kind==0.0 ? 24.0 : 12.0);
        vec4 structure = vehicle_structure_finish(detail_uv,kind);
        ROUGHNESS = structure.g;
        METALLIC = structure.b;
        CLEARCOAT = structure.a;
        AO = structure.r;
        NORMAL = vehicle_apply_normal(NORMAL,VERTEX,detail_uv,
            vehicle_structure_detail(detail_uv,kind),vehicle_structure_strength);
        // Window/gasket and grille boundaries define structural recesses, never decals.
        NORMAL = vehicle_apply_normal(NORMAL,VERTEX,art,vehicle_panel_detail(UV),
            vehicle_structure_strength*.85);
    }
#endif
#endif
#ifdef RW_VEHICLE_FRAME
    if (vehicle_structure_enabled) {
        vec2 detail_uv = vec2(UV.x,-UV.y)*12.0;
        vec4 structure = vehicle_structure_finish(detail_uv,4.0);
        ROUGHNESS = structure.g;
        METALLIC = structure.b;
        SPECULAR = .45;
        AO = structure.r;
        NORMAL = vehicle_apply_normal(NORMAL,VERTEX,detail_uv,
            vehicle_structure_detail(detail_uv,4.0),vehicle_structure_strength);
        NORMAL = vehicle_apply_normal(NORMAL,VERTEX,UV,vehicle_recess_detail(UV),
            vehicle_structure_strength*.7);
    }
#endif
#ifdef RW_TIRE
    ROUGHNESS = .89;
    SPECULAR = .19;
#ifdef RW_WHEEL_ATLAS
    // Twelve wheel faces on a 54-texel pitch; the surrounding ring is rubber.
    // Stock UVs already select the street/off-road tread strips or a plain slick.
    vec2 wheel_px = fract(vec2(UV.x,-UV.y)) * 256.0;
    vec2 hub = mod(wheel_px,vec2(54.0)) - vec2(27.0);
    float face = (1.0-step(216.0,wheel_px.x))*(1.0-step(162.0,wheel_px.y));
    float radius = length(hub);
    float rim = vehicle_wheel_rim(UV);
    float lip = smoothstep(11.5,14.0,radius);
    // A shallow polished bevel catches a small highlight only near the reflection angle.
    float rim_detail = 1.0-smoothstep(.8,3.0,length(fwidth(UV)*256.0));
    CLEARCOAT = wheel_shine_strength*rim*lip*rim_detail;
    CLEARCOAT_ROUGHNESS = .14;
    ROUGHNESS = mix(.84,mix(.32,.18,lip),rim);
    SPECULAR = mix(.19,.50,rim);
    METALLIC = .94*rim;
    if (vehicle_structure_enabled) {
        float kind = rim>.5 ? (lip>.5 ? 3.0 : 2.0) : 6.0;
        vec2 detail_uv = vec2(UV.x,-UV.y)*24.0;
        vec4 structure = vehicle_structure_finish(detail_uv,kind);
        ROUGHNESS = structure.g;
        METALLIC = structure.b;
        AO = structure.r;
        NORMAL = vehicle_apply_normal(NORMAL,VERTEX,detail_uv,
            vehicle_structure_detail(detail_uv,kind),vehicle_structure_strength);
        if (rim>.5)
            NORMAL = vehicle_apply_normal(NORMAL,VERTEX,UV,vehicle_recess_detail(UV),
                vehicle_structure_strength*.65);
    }
    // An analytic rubber tread slope in the wheel's UV frame. Fade the relief
    // before it becomes subpixel. Wheel UVs remain attached to the spinning mesh.
    float tread = smoothstep(179.0,182.0,wheel_px.y);
    float street = step(216.0,wheel_px.y);
    float lateral = (wheel_px.y-mix(198.0,236.0,street))/18.0;
    float cycles = mix(8.0,18.0,street);
    float u = UV.x*cycles + .56*abs(lateral);
    float band = 1.0-smoothstep(.14,.46,fwidth(u));
    float groove = sin(TAU*u);
    float slope = sin(2.0*TAU*u)*smoothstep(-.25,.8,groove);
    vec3 dpdx = dFdx(VERTEX), dpdy = dFdy(VERTEX);
    vec3 du = cross(dpdy,NORMAL)*dFdx(UV.x) + cross(NORMAL,dpdx)*dFdy(UV.x);
    vec3 dv = cross(dpdy,NORMAL)*dFdx(UV.y) + cross(NORMAL,dpdx)*dFdy(UV.y);
    float orientation = sign(dot(dpdx,cross(dpdy,NORMAL)));
    vec3 toward_u = du*inversesqrt(max(dot(du,du),1e-12));
    vec3 toward_v = dv*inversesqrt(max(dot(dv,dv),1e-12));
    vec3 tread_slope = tread*band*slope*mix(.14,.075,street)*(toward_u-.6*sign(lateral)*toward_v);
    // Round the shoulder between bead and contact surface. UV directions mirror with the wheel.
    float shoulder = face*smoothstep(17.0,25.0,radius);
    vec3 radial = (hub.x*toward_u-hub.y*toward_v)/max(radius,1.0);
    float rim_bevel = 1.3*wheel_shine_strength*rim*lip*rim_detail;
    NORMAL = normalize(NORMAL + orientation*(tread_slope+(.32*shoulder+rim_bevel)*radial));
    ROUGHNESS = mix(ROUGHNESS,.91,tread);
    // Keep the very dark authored rubber readable under local illumination.
    ALBEDO += vec3(.012,.013,.014)*(1.0-rim);
#endif
#endif
#ifdef RW_GLASS
    // The opaque glazing next pass owns standalone glass surfaces too.
    discard;
#endif
#ifdef RW_LENS
    ROUGHNESS=.27;
    SPECULAR=.44;
#endif
#ifdef RW_PAINT_LIQUID
    // Dense pigmented lacquer: original product colour drives both body and sheen.
    float pigment_peak = max(max(ALBEDO.r,ALBEDO.g),ALBEDO.b);
    float pigment_value = mix(.012,.45,smoothstep(.012,.15,pigment_peak));
    ALBEDO *= pigment_value/max(pigment_peak,.001);
    ROUGHNESS = .19;
    SPECULAR = .45;
    METALLIC = .32;
    CLEARCOAT = .35;
    CLEARCOAT_ROUGHNESS = .16;
    EMISSION += ALBEDO*.10;
    float liquid_edge = pow(1.0-clamp(dot(NORMAL,VIEW),0.0,1.0),2.0);
    color.a = .76+.16*liquid_edge;
#endif
#ifdef RW_PAINT_BOTTLE
    // A clear container, not smoked vehicle glazing; leave the coloured fill visible.
    float bottle_edge = pow(1.0-clamp(dot(NORMAL,VIEW),0.0,1.0),3.0);
    ALBEDO = vec3(.10,.13,.15);
    ROUGHNESS = .14;
    SPECULAR = .45;
    METALLIC = 0.0;
    color.a *= .055+.20*bottle_edge;
#endif
#ifdef RW_SHOWROOM_METAL
    // UV-aligned OpenGL normals and linear ORM separate steel, coating and grips.
    vec2 showroom_uv = vec2(UV.x,-UV.y);
    vec3 detail = texture(showroom_normal_map,showroom_uv).rgb*2.0-1.0;
    vec3 finish = texture(showroom_orm_map,showroom_uv).rgb;
    vec3 dpdx = dFdx(VERTEX), dpdy = dFdy(VERTEX);
    vec2 duvdx = dFdx(showroom_uv), duvdy = dFdy(showroom_uv);
    vec3 tangent = cross(dpdy,NORMAL)*duvdx.x + cross(NORMAL,dpdx)*duvdy.x;
    vec3 bitangent = cross(dpdy,NORMAL)*duvdx.y + cross(NORMAL,dpdx)*duvdy.y;
    float scale = inversesqrt(max(max(dot(tangent,tangent),dot(bitangent,bitangent)),1e-12));
    NORMAL = normalize(NORMAL*max(detail.z,.1) + showroom_detail_strength*scale*
        (tangent*detail.x-bitangent*detail.y));
    ROUGHNESS = finish.g;
    METALLIC = finish.b;
    SPECULAR = .5;
    AO = finish.r;
    AO_LIGHT_AFFECT = .2;
    CLEARCOAT = .08*(1.0-METALLIC)*(1.0-smoothstep(.6,.75,ROUGHNESS));
    CLEARCOAT_ROUGHNESS = .28;
#endif
#ifdef RW_VEHICLE_FINISH
    finish_f0 = .16*SPECULAR*SPECULAR;
    finish_metallic = METALLIC;
    finish_paint = 0.0;
    finish_coat = 0.0;
    finish_coat_roughness = .18;
#ifdef RW_PAINT
    finish_paint = paint_environment;
    finish_coat = CLEARCOAT;
    finish_coat_roughness = mix(CLEARCOAT_ROUGHNESS,vehicle_paint_coat_roughness,paint_environment);
#ifdef RW_GARAGE
    // Direct fixture highlights use the captured coat; diffuse sky stays subdued.
    CLEARCOAT *= 1.0-paint_environment;
    float garage_edge = pow(1.0-clamp(dot(NORMAL,VIEW),0.0,1.0),3.0);
    RADIANCE = vec4(vec3(0.0),paint_environment*mix(.94,.996,garage_edge));
#endif
#endif
#ifdef RW_WHEEL_ATLAS
    finish_coat_normal = NORMAL;
    finish_coat = CLEARCOAT;
    finish_coat_roughness = CLEARCOAT_ROUGHNESS;
#endif
#ifdef RW_TRACK_LIGHT
    // Godot samples clearcoat sky IBL separately from the RADIANCE override.
    // Keep the captured lobe for local lights, but block outdoor IBL below roofs.
    CLEARCOAT *= 1.0-shelter;
#ifdef RW_PAINT
    // Keep the captured direct-light coat, but do not wash enamel edges with sky IBL.
    // Trim and exposed damage metal retain their own environment response.
    CLEARCOAT *= 1.0-paint_environment;
    float paint_edge = pow(1.0-clamp(dot(NORMAL,VIEW),0.0,1.0),3.0);
    float sky_rejection = paint_environment*mix(.94,.996,paint_edge);
    RADIANCE.a = mix(RADIANCE.a,1.0,sky_rejection);
#endif
#endif
#endif
#else
    ROUGHNESS = 1.0;
#endif
#ifdef RW_FOG
#ifndef RW_CHROME
    FOG = vec4(original_fog_color, original_fog_amount);
#endif
#endif
#ifdef RW_ROAD
    vec2 floor_xz = world_position.xz;
    vec2 detail_uv = floor_xz*ground_blend.y;
    float flecks = texture(ground_layers,detail_uv).r;
    float clusters = texture(ground_layers,detail_uv.yx*.32+vec2(.31,.57)).r;
    float grain = (.65*flecks+.35*clusters)*2.0-1.0;
    float macro = texture(ground_layers,floor_xz*.018).g*2.0-1.0;
    float patches = texture(ground_layers,floor_xz*.11).b;
    float compact = .48;
    float edge = 0.0;
    float tracks = 0.0;
    float coating = 1.0;
#ifdef RW_AGGREGATE
    compact = .20;
#endif
#ifdef RW_SOFT_GROUND
    compact = .06;
    coating = .42;
#endif
#ifdef RW_ICE
    coating = .32;
#endif
    vec3 track_pigment = ground_wear_tint;
    vec3 shoulder_pigment = ground_edge_tint;
#ifdef RW_SAND
    track_pigment = mix(track_pigment,vec3(-.22,-.29,-.34),.4);
    shoulder_pigment = mix(shoulder_pigment,vec3(.22,.18,.09),.55);
#endif
#ifdef RW_SNOW
    compact = .09;
    coating = .84;
#endif
#ifdef RW_METAL_FLOOR
    coating = .40;
    compact = .77;
    shoulder_pigment = vec3(-.08,-.075,-.065);
#endif
#ifdef RW_STONE
    coating = .66;
    compact = .36;
#endif
#ifdef RW_COURSE
#ifndef RW_TUNNEL_LANE
    vec3 course = course_distance(world_position);
    float d = course.x;
    float width = ground_path_shape.y;
    float reception = course.z*smoothstep(.42,.78,(mat3(INV_VIEW_MATRIX)*NORMAL).y);
    float soft = width + min(.85, fwidth(d)*.5);
    float wheel = 1.0-smoothstep(width*.22,soft,abs(d-ground_path_shape.x-.19*macro));
    float swept = 1.0-smoothstep(ground_path_shape.x,ground_path_shape.x+width*3.3,d);
    tracks = mix(wheel,swept,ground_path_shape.w)*(.36+.64*smoothstep(.10,.83,patches))*reception;
    float rim = d/max(course.y,.1);
    edge = smoothstep(.65,1.0,rim)*(1.0-smoothstep(1.02,1.35,rim))*reception;
    compact=clamp(compact+ground_blend.w*(.68*tracks-.42*edge),0.0,1.0);
#endif
#endif
#ifdef RW_TUNNEL_LANE
    // The original dirt-road strip spans V=0..1 between its two curbs.
    // Wheel paths follow its bends. Wear breaks up and drifts within the strip.
    float lateral = abs(UV.y-.5)*2.0;
    edge = smoothstep(.72,.99,lateral);
    float path_offset = abs(lateral-(.32+.045*macro));
    tracks = (1.0-smoothstep(.045,.24,path_offset))*smoothstep(.10,.72,patches);
    compact = clamp(.48+.42*tracks-.45*edge,0.0,1.0);
#endif
#ifdef RW_CURB
    compact = .35;
    edge = .45;
#endif
    // An artist can place one local deposit per track in world XZ, with elliptical falloff.
    float deposit = 0.0;
    if (ground_grime_patch.z>0.0 && ground_grime_patch.w>0.0) {
        vec2 local=(floor_xz-ground_grime_patch.xy)/ground_grime_patch.zw;
        deposit=(1.0-smoothstep(.25,1.0,length(local)))*smoothstep(.20,.75,patches);
    }
    float loose = clamp(1.0-compact+.17*grain+.24*deposit+.25*macro+.24*(patches-.5),0.0,1.0);
    vec3 wear = ground_blend.w*(edge*(.45+.55*patches)*shoulder_pigment
        + tracks*track_pigment-deposit*vec3(.21,.17,.13));
    vec3 pigment = vec3(1.0)+coating*(ground_blend.x*grain*(.55+loose)
        + ground_blend.z*macro*vec3(1.0,.91,.80)+ wear);
    ALBEDO *= max(pigment, vec3(.35));
#ifdef RW_SAND
    loose = mix(.60,1.0,loose);
#endif
#ifdef RW_SOFT_GROUND
    loose = mix(.80,1.0,loose);
#endif
#ifdef RW_SNOW
    loose = clamp(.88-.72*tracks*ground_blend.w+.12*macro+.1*grain,0.0,1.0);
#endif
    ROUGHNESS = mix(ground_finish.x,ground_finish.y,loose);
#ifdef RW_ICE
    ROUGHNESS = clamp(ROUGHNESS-.33,.16,.60);
#endif
    // Grounded tires mask the local receiving surface. Height rejection keeps
    // lifted wheels and traffic on another deck from darkening this road.
    float contact = 0.0;
    if (ground_finish.z>0.0 && length(VERTEX)<34.0) {
        for (int i=0;i<8;i++) {
            vec4 wheel = texelFetch(tire_contacts,ivec2(i,0),0);
            if (wheel.w<=0.0) break;
            float reach = length(floor_xz-wheel.xz)/wheel.w;
            float vertical = 1.0-smoothstep(.09,.68,abs(world_position.y-wheel.y));
            contact = max(contact,(1.0-smoothstep(.15,1.6,reach))*vertical);
        }
    }
    float occlusion = ground_finish.z*max(contact*.72,edge*(.25+.21*shelter));
    ALBEDO *= 1.0-occlusion;
    AO = 1.0-.4*occlusion;
    AO_LIGHT_AFFECT = .2;
    SPECULAR = 0.43;
#endif
#ifdef RW_PROFILE
    profile_f0 = .16*SPECULAR*SPECULAR;
    if (relief_active) {
        vec3 n = normalize(NORMAL);
        vec2 coords = UV;
        vec3 tangent = TANGENT;
        vec3 binormal = BINORMAL;
        if (relief_planar) {
            coords = world_position.xz;
            tangent = VIEW_MATRIX[0].xyz;
            binormal = -VIEW_MATRIX[2].xyz;
        }
        tangent -= n*dot(n,tangent);
        float length_sq = dot(tangent,tangent);
        tangent *= inversesqrt(max(.00001,length_sq));
        vec3 b = cross(n,tangent)*sign(dot(cross(n,tangent),binormal));
        float distance_to_eye = length(VERTEX);
        float fade = 1.0-smoothstep(relief_fade.x,relief_fade.y,distance_to_eye);
        float micro_fade = 1.0-smoothstep(.5*relief_fade.x,.65*relief_fade.y,distance_to_eye);
        // Follow the same worn line and loose shoulder as the pigment pass.
#ifdef RW_COURSE
#ifndef RW_TUNNEL_LANE
        float grain_strength = 1.0 + ground_blend.w*(.18*edge-.42*tracks);
        fade *= grain_strength;
        micro_fade *= grain_strength;
#endif
#endif
        vec3 meso = detail_layer(relief_meso,coords*relief_layers.x,relief_layers.z*fade);
        vec3 micro = detail_layer(relief_micro,coords*relief_layers.y,relief_layers.w*micro_fade);
        vec3 detail = reorient_detail(meso,micro);
        vec3 resolved = normalize(tangent*detail.x+b*detail.y+n*detail.z);
        NORMAL = mix(n,resolved,step(.0001,length_sq));
        float rough = relief_finish.x;
#ifdef RW_ROAD
        rough += clamp((ROUGHNESS-.75)*.35,-.08,.08);
#endif
        float variance = dot(dFdx(NORMAL),dFdx(NORMAL))+dot(dFdy(NORMAL),dFdy(NORMAL));
        ROUGHNESS = min(1.0,sqrt(rough*rough+min(.12,relief_finish.w*variance)));
        METALLIC = relief_finish.y;
        SPECULAR = relief_finish.z;
        profile_f0 = .16*SPECULAR*SPECULAR;
    }
#endif
#ifdef RW_ROAD
    // Local red spill plus the view-dependent reflection of each brake lens.
    // Evaluate in the receiving road's tangent plane so the marks follow banks and ramps.
    vec3 road_n = normalize(mat3(INV_VIEW_MATRIX)*NORMAL);
    vec3 eye_dir = normalize(CAMERA_POSITION_WORLD-world_position);
    float polish = 1.0-clamp(ROUGHNESS,0.0,1.0);
    for (int lamp=0;lamp<16;++lamp) {
        vec4 src = texelFetch(tire_contacts,ivec2(lamp,1),0);
        if (src.w<.5) break;
        vec3 to_lamp = src.xyz-world_position;
        float dist2 = dot(to_lamp,to_lamp);
        if (dist2>22.0) continue;
        float height = dot(to_lamp,road_n);
        if (height<=.02 || height>2.2) continue;
        vec3 rear = texelFetch(tire_contacts,ivec2(lamp,2),0).xyz;
        vec3 offset = -to_lamp+height*road_n;
        float along = dot(offset,rear);
        float side = dot(offset,normalize(cross(road_n,rear)));
        float edge = smoothstep(-.30,.12,along)*(1.0-smoothstep(1.6,3.3,along));
        float spill = exp(-side*side/(.08+.14*max(0.0,along)))*height/(.32+dist2);
        float alignment = max(0.0,dot(reflect(-normalize(to_lamp),road_n),eye_dir));
        float sheen = pow(alignment,mix(9.0,54.0,polish))*(.07+.49*polish)/(.65+.25*dist2);
        EMISSION += vec3(1.0,.022,.009)*edge*(1.0-smoothstep(1.1,2.2,height))
                  *(.36*spill*(.035+.86*ALBEDO.r)+.29*sheen);
    }
#endif
#ifdef RW_ROOM_SURFACE
    vec2 texel = 1.0/vec2(textureSize(diffuse_map,0));
    vec2 slope = vec2(room_height(UV+vec2(texel.x,0.0))-room_height(UV-vec2(texel.x,0.0)),
                      room_height(UV+vec2(0.0,texel.y))-room_height(UV-vec2(0.0,texel.y)))*.32;
    vec3 n = normalize(NORMAL);
    vec3 dx = dFdx(VERTEX), dy = dFdy(VERTEX);
    vec2 du = dFdx(UV), dv = dFdy(UV);
    vec3 perp_y = cross(dy,n), perp_x = cross(n,dx);
    vec3 t = perp_y*du.x + perp_x*dv.x;
    vec3 b = perp_y*du.y + perp_x*dv.y;
    float norm = inversesqrt(max(max(dot(t,t),dot(b,b)),1e-10));
    slope *= 1.0-smoothstep(6.0,22.0,length(VERTEX));
    NORMAL = normalize(n + norm*(t*slope.x-b*slope.y));
    vec2 atlas = fract(UV);
    ROUGHNESS = .75;
    METALLIC = .02;
    if (room_material_kind == 1) { // original floor slabs and inset service grates
        ROUGHNESS = .59;
        METALLIC = .78;
        if (atlas.x>.42 && atlas.x<.99 && ((atlas.y>.35 && atlas.y<.42) || (atlas.y>.49 && atlas.y<.56))) {
            ROUGHNESS = .73;
            METALLIC = .88;
        }
    } else if (room_material_kind == 2) { // mineral wall/post surface
        ROUGHNESS = .94;
        METALLIC = 0.0;
    } else if (room_material_kind == 3) { // roof truss steel
        ROUGHNESS = .68;
        METALLIC = .84;
    } else if (room_material_kind == 4) { // original hazard door and bare hardware
        if (atlas.x<.15 || atlas.x>.84 || atlas.y>.73) {
            ROUGHNESS = .62;
            METALLIC = .88;
        }
    } else if (room_material_kind == 5) { // polished lift piston above its coated base
        if (atlas.y<.245) {
            ROUGHNESS = .30;
            METALLIC = .96;
        } else if (atlas.y>.29 && atlas.y<.325) {
            ROUGHNESS = .50;
            METALLIC = .90;
        }
    } else if (room_material_kind == 6) { // coated equipment panels and exposed frame
        if (atlas.x<.065 || atlas.x>.94 || (atlas.y>.65 && atlas.y<.70)) {
            ROUGHNESS = .59;
            METALLIC = .88;
        }
    } else if (room_material_kind == 7) { // woven cage and frame
        ROUGHNESS = .62;
        METALLIC = .92;
    } else if (room_material_kind == 8) { // display cabinet rails
        if (atlas.x<.25 || atlas.x>.74) {
            ROUGHNESS = .54;
            METALLIC = .86;
        }
    } else if (room_material_kind >= 9) { // service covers, mesh gate and roof grille
        ROUGHNESS = .66;
        METALLIC = .90;
    }
    // Use only detail already present in the original artwork. No replacement
    // pattern, steel-colour overlay or procedural wear is applied to ALBEDO.
    float original_grain = dot(texture(diffuse_map,UV).rgb,vec3(.213,.715,.072));
    float broad_grain = dot(textureLod(diffuse_map,UV,3.0).rgb,vec3(.213,.715,.072));
    float wear = clamp((original_grain-broad_grain)/(broad_grain+.012),-.6,.6);
    ROUGHNESS = clamp(ROUGHNESS+wear*.045,.28,.98);
    float normal_variance = max(dot(dFdx(NORMAL),dFdx(NORMAL)),dot(dFdy(NORMAL),dFdy(NORMAL)));
    ROUGHNESS = min(.98,sqrt(ROUGHNESS*ROUGHNESS+min(normal_variance,.10)));
    SPECULAR = .5;
#ifdef RW_DISPLAY_RECESS
    ROUGHNESS = mix(ROUGHNESS,.89,recess);
    METALLIC = mix(METALLIC,.04,recess);
    SPECULAR = mix(SPECULAR,.22,recess);
#endif
#endif
#ifdef RW_TUNNEL_DAYLIGHT
    // Daylight admitted by the glass tube, feathered across the two approach ramps.
    tunnel_daylight = smoothstep(-1083.0,-1062.0,world_position.x)
                    * (1.0-smoothstep(-700.0,-680.0,world_position.x))
                    * (1.0-smoothstep(27.0,33.0,abs(world_position.z-265.0)))
                    * smoothstep(0.0,.23,weather_sun.y)*cloud_light;
#endif
#ifdef RW_TUNNEL_CAUSTICS
    // Back-project the receiving point along the refracted sun ray to the stock water sheet.
    float depth = max(8.25-world_position.y,0.0);
    vec2 ray = .75*weather_sun.xz;
    vec2 refracted_slope = ray*inversesqrt(max(.1,1.0-dot(ray,ray)));
    vec2 hit = world_position.xz + depth*refracted_slope;
    float exposure = smoothstep(.0,.22,weather_sun.y)*cloud_light;
    transmitted_caustic = exposure*caustic_irradiance(hit,water_seconds)*tunnel_wave_focus(hit,water_seconds)
                          *(1.0-smoothstep(18.0,75.0,length(VERTEX)));
#ifdef RW_CAUSTIC_ROAD
    transmitted_caustic = exposure*tunnel_road_irradiance(world_position,refracted_slope,water_seconds)
        *(1.0-smoothstep(18.0,75.0,length(VERTEX)))
        *smoothstep(.22,.75,(mat3(INV_VIEW_MATRIX)*NORMAL).y);
#endif
#endif
#ifdef RW_TUNNEL_CAR
    vec3 bounce_response = ALBEDO*(1.0-METALLIC)
                         + mix(vec3(.04),ALBEDO,METALLIC)*(1.0-.65*ROUGHNESS);
    EMISSION += tunnel_road_bounce*bounce_response;
    if (tunnel_beam_source.z>0.0 && world_position.y<8.25 && world_position.y>-7.0
            && abs(world_position.z-265.0)<32.0 && abs(world_position.x+880.5)<201.0) {
        vec2 horizontal = .75*tunnel_beam_source.xy;
        float vertical = sqrt(max(.1,1.0-dot(horizontal,horizontal)));
        vec3 incoming = vec3(horizontal.x,vertical,horizontal.y);
        vec3 normal_world = normalize(mat3(INV_VIEW_MATRIX)*NORMAL);
        float irradiance = tunnel_road_irradiance(world_position,horizontal/vertical,tunnel_beam_seconds)
                         * max(0.0,dot(normal_world,incoming))*cloud_light;
        float sheen = .07+.29*pow(1.0-clamp(dot(NORMAL,VIEW),0.0,1.0),3.0);
        vec3 response = .82*ALBEDO+vec3(sheen)*(1.0-.7*ROUGHNESS);
        EMISSION += vec3(.49,.84,1.0)*response*irradiance*min(tunnel_beam_source.z,5.0);
    }
#endif
#ifdef RW_TRACK_LIGHT
    if (interior_lit) {
        vec3 n = normalize(mat3(INV_VIEW_MATRIX)*NORMAL);
        EMISSION+=ALBEDO*interior_irradiance(world_position,n);
    }
#endif
#ifdef RW_GLASS_ROOF
    float pane=smoothstep(.025,.13,dot(texture(diffuse_map,UV).rgb,vec3(.2126,.7152,.0722)));
    color.a=mix(1.0,station_pane_opacity,pane);
    // A blurred opaque-scene sample diffuses exterior detail through the glazing.
    // Keep the original mullions opaque and exclude them from the frost response.
    vec3 diffuse_background=textureLod(station_background,SCREEN_UV,3.5).rgb;
    ALBEDO=mix(ALBEDO,vec3(.36,.43,.46),pane*station_frost);
    EMISSION+=diffuse_background*.28*pane*station_frost;
    ROUGHNESS=mix(.9,mix(.32,.94,station_frost),pane);
    METALLIC=0.0;
    SPECULAR=mix(.3,.18,station_frost*pane);
#endif
#ifdef RW_ALPHA
    ALPHA = color.a;
#ifdef RW_ALPHA_SCISSOR
    ALPHA_SCISSOR_THRESHOLD = 0.001;
#endif
#endif
}

#ifdef RW_SURFACE_LIGHT
void light() {
    float n_l=max(dot(NORMAL,LIGHT),0.0);
    float visibility=1.0;
#ifdef RW_TRACK_LIGHT
    visibility=LIGHT_IS_DIRECTIONAL ? (1.0-shelter)*cloud_light : 1.0;
#endif
    vec3 incident=LIGHT_COLOR*ATTENUATION*visibility;
    vec3 specular_incident=incident;
#ifdef RW_VEHICLE_FINISH
    if (LIGHT_IS_DIRECTIONAL) specular_incident*=vehicle_directional_specular;
    specular_incident*=mix(1.0,vehicle_paint_highlight_gain,finish_paint);
#endif
    vec3 h=normalize(VIEW+LIGHT);
    float n_h=max(dot(NORMAL,h),0.0), n_v=max(dot(NORMAL,VIEW),.001);
    float a2=max(pow(ROUGHNESS,4.0),.002);
    float d=(n_h*n_h)*(a2-1.0)+1.0;
    float vis=.5/max(n_l*sqrt(a2+(1.0-a2)*n_v*n_v)+n_v*sqrt(a2+(1.0-a2)*n_l*n_l),.001);
    float l_h=clamp(dot(LIGHT,h),0.0,1.0);
    float grazing=pow(1.0-l_h,5.0);
    float fd90=2.0*l_h*l_h*ROUGHNESS-.5;
    float diffuse=n_l*(1.0+fd90*pow(1.0-n_v,5.0))*(1.0+fd90*pow(1.0-n_l,5.0))/PI;
    float f0=.16*.2*.2;
#ifdef RW_WATER
    f0=.020;
#endif
#ifdef RW_ROAD
    f0=.16*.43*.43;
#ifdef RW_SAND
    f0=.012;
#endif
#ifdef RW_SNOW
    f0=.020;
#endif
#ifdef RW_ICE
    f0=.028;
#endif
#endif
#ifdef RW_VEHICLE_FINISH
    f0=finish_f0;
#endif
#ifdef RW_VEHICLE_FINISH
    float coat=finish_coat*mix(.04,1.0,grazing);
    float coat_a2=max(pow(finish_coat_roughness,4.0),.0004);
    float coat_n_h=max(dot(normalize(mix(NORMAL,finish_coat_normal,finish_paint)),h),0.0);
    float coat_n_l=max(dot(normalize(mix(NORMAL,finish_coat_normal,finish_paint)),LIGHT),0.0);
    float coat_d=coat_n_h*coat_n_h*(coat_a2-1.0)+1.0;
    SPECULAR_LIGHT+=specular_incident*(coat_n_l*SPECULAR_AMOUNT*coat*coat_a2/(PI*coat_d*coat_d*max(4.0*l_h*l_h,.001)));
    incident*=1.0-coat;
    specular_incident*=1.0-coat;
#endif
#ifdef RW_TUNNEL_DAYLIGHT
    if (LIGHT_IS_DIRECTIONAL) {
        float sun_power = dot(LIGHT_COLOR,vec3(.213,.715,.072));
        float facing = clamp(dot(NORMAL,VIEW),0.0,1.0);
        float grazing = (1.0-facing)*(1.0-facing);
        // Diffuse skylight reveals the road artwork; a soft dielectric reflection
        // gives the wet shoulders and glazing a pale-blue sheen at grazing angles.
        DIFFUSE_LIGHT += sun_power*tunnel_daylight*vec3(.19,.33,.40);
        vec3 sky_sheen = vec3(.006,.030,.044)*(.34+.66*grazing);
#ifdef RW_CAUSTIC_ROAD
        // Keep the base asphalt visible between pools of reflected light.
        sky_sheen *= vec3(.65,.49,.43);
#endif
#ifdef RW_WATER_UNDERSIDE
        // Look back along the refracted ray through the wavy surface. A broad
        // aureole around the solar highlight stays visible through the moving water.
        vec2 sun_xz = .75*weather_sun.xz;
        vec3 sun_ray = vec3(sun_xz.x,sqrt(max(0.0,1.0-dot(sun_xz,sun_xz))),sun_xz.y);
        vec3 world_n = mat3(INV_VIEW_MATRIX)*NORMAL;
        vec3 eye_ray = normalize(-(mat3(INV_VIEW_MATRIX)*VIEW)+vec3(world_n.x,0.0,world_n.z)*.48);
        float alignment = max(0.0,dot(eye_ray,sun_ray));
        float sun_glow = .58*pow(alignment,4.0)+.42*pow(alignment,18.0);
        sky_sheen = mix(vec3(.008,.027,.066),vec3(.036,.104,.136),smoothstep(.03,.89,eye_ray.y))
                  + vec3(.22,.32,.34)*sun_glow
                  + vec3(.012,.028,.036)*transmitted_caustic;
        float lace = tunnel_surface_caustic(world_position.xz,water_seconds);
        sky_sheen *= .82;
        sky_sheen += vec3(.065,.14,.17)*lace;
#endif
        SPECULAR_LIGHT += sun_power*tunnel_daylight*sky_sheen;
    }
#endif
#ifdef RW_TUNNEL_CAUSTICS
    if (LIGHT_IS_DIRECTIONAL) {
        // The transparent water transmits a separate, spectrally filtered sunlight lobe.
        vec3 transmission = vec3(.42,.70,.74);
#ifdef RW_WATER_UNDERSIDE
        transmission = vec3(.11,.23,.29);
#endif
        vec3 daylight = mix(vec3(dot(LIGHT_COLOR,vec3(.213,.715,.072))),LIGHT_COLOR,.32);
        DIFFUSE_LIGHT += daylight*transmission*transmitted_caustic;
#ifdef RW_CAUSTIC_ROAD
        SPECULAR_LIGHT += daylight*vec3(.006,.014,.014)*transmitted_caustic;
#endif
    }
#endif
#ifdef RW_VEHICLE_FINISH
    // Custom race lighting must suppress diffuse on conductors just like Godot's BRDF.
    DIFFUSE_LIGHT+=incident*diffuse*(1.0-finish_metallic);
#else
    DIFFUSE_LIGHT+=incident*diffuse;
#endif
#ifdef RW_LEAF
#ifndef RW_TREE_SHADER
    DIFFUSE_LIGHT+=incident*(1.0/PI-diffuse)*.24*ALBEDO;
#endif
#endif
#ifdef RW_TREE_SHADER
    float back_face = max(-dot(NORMAL,LIGHT),0.0);
    float forward_scatter = pow(max(dot(-LIGHT,VIEW),0.0),4.0);
    float transmission = foliage_transmission * back_face * (.45 + 1.55*forward_scatter);
    // DIFFUSE_LIGHT is multiplied by ALBEDO by Godot. Tint only the transmitted lobe.
    vec3 pigment = mix(vec3(1.0),sqrt(max(ALBEDO,vec3(0.0))),.35);
    DIFFUSE_LIGHT += incident * pigment * transmission / PI;
#endif
    float grazing_reflectance=1.0;
#ifdef RW_ROAD
#ifndef RW_ICE
    // Dust and aggregate spread glancing reflections over a broad lobe.
    grazing_reflectance=max(f0,1.0-ROUGHNESS);
#endif
#endif
    vec3 base_reflectance=vec3(f0);
#ifdef RW_VEHICLE_FINISH
    base_reflectance=mix(base_reflectance,ALBEDO,finish_metallic);
#endif
#ifdef RW_PROFILE
    if (relief_active) {
        base_reflectance=mix(vec3(profile_f0),ALBEDO,METALLIC);
        grazing_reflectance=mix(max(profile_f0,1.0-ROUGHNESS),1.0,METALLIC);
    }
#endif
    vec3 fresnel=mix(base_reflectance,vec3(grazing_reflectance),grazing);
    SPECULAR_LIGHT+=specular_incident*(n_l*SPECULAR_AMOUNT*fresnel*vis*a2/(PI*d*d));
}
#endif
