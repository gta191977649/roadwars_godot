shader_type spatial;
render_mode cull_back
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
#ifdef RW_DEPTH_WRITE
    ,depth_draw_always
#else
    ,depth_draw_never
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
uniform vec4 tint : source_color = vec4(1.0);
uniform vec4 original_vertex_override = vec4(0.0, 0.0, 0.0, -1.0);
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

#ifdef RW_ENHANCED
#include "cloud_layers.gdshaderinc"
uniform vec3 weather_sun;
uniform float cloud_shadow_strength;
#include "track_cover.gdshaderinc"
uniform vec4 indoor_ambient : source_color;
#ifdef RW_BODY_ATLAS
// Linear material coverage. Red = glazing, green = lens, blue = grille/trim.
uniform sampler2D vehicle_finishes : filter_linear_mipmap_anisotropic, repeat_disable;
uniform vec2 finish_tile;
#endif
#ifdef RW_VEHICLE_FINISH
varying float finish_f0;
varying float finish_coat;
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
uniform bool room_reflections;
uniform sampler2D interior_grid : filter_nearest, repeat_disable;
uniform sampler2D interior_probes : filter_linear, repeat_disable;
uniform sampler2D interior_live : filter_nearest, repeat_disable;
uniform sampler2D interior_room : filter_linear_mipmap, repeat_enable;
uniform vec4 interior_bounds;

vec3 interior_irradiance(vec3 p, vec3 n) {
    vec2 lookup=(p.xz-interior_bounds.xy)*interior_bounds.zw;
    if (any(lessThan(lookup,vec2(0.0))) || any(greaterThanEqual(lookup,vec2(1.0)))) return vec3(0.0);
    ivec4 ids=ivec4(textureLod(interior_grid,lookup,0.0)+.5)-1;
    vec2 size=vec2(textureSize(interior_probes,0));
    vec3 result=vec3(0.0);
    for (int j=0;j<4;j++) {
        int id=ids[j];
        if (id<0) break;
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
        float cone=clamp((-dot(aim.xyz,delta)*inversesqrt(max(.001,d2))-aim.w)/(1.0-aim.w),0.0,1.0);
        float live=texelFetch(interior_live,ivec2(id%256,id/256),0).r;
        float edge=max(0.0,1.0-pow(d2/(lamp.w*lamp.w),2.0));
        result+=field.rgb*edge + power.rgb*(power.w*cone*edge*edge*field.a*(1.0-live)
            *max(dot(n,delta*inversesqrt(max(.001,d2))),0.0)/max(1.0,d2));
    }
    return result;
}
varying vec3 world_position;
#ifdef RW_GARAGE
varying vec3 room_irradiance;
#endif
varying float shelter;
varying float cloud_light;

#endif
void vertex() {
#ifdef RW_ENHANCED
    world_position=(MODEL_MATRIX*vec4(VERTEX,1.0)).xyz;
#ifdef RW_GARAGE
    room_irradiance=interior_lit ? interior_irradiance(world_position,normalize(MODEL_NORMAL_MATRIX*NORMAL)) : vec3(0.0);
#endif
    cloud_light = 1.0;
    if (cloud_shadow_strength > 0.0)
        cloud_light -= cloud_shadow_strength * cloud_opacity((MODEL_MATRIX * vec4(VERTEX,1.0)).xyz, weather_sun, TIME);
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
}

vec3 decode_color(vec3 color) {
    return mix(color / 12.92, pow((color + 0.055) / 1.055, vec3(2.4)),
               step(vec3(0.04045), color));
}
void fragment() {
    vec4 color = texture(diffuse_map, UV) * tint;
    vec4 original_color = original_vertex_override.a >= 0.0 ? original_vertex_override : COLOR;
    vec3 baked_color = decode_color(original_color.rgb);
#ifdef RW_ENHANCED
    // Lift baked shade in linear space without changing the hue of the artist's tint.
    float baked_luminance = dot(baked_color, vec3(0.2126, 0.7152, 0.0722));
    float shade_lift = mix(1.0, inversesqrt(max(baked_luminance, 0.04)), 0.45);
    baked_color = min(baked_color * shade_lift, vec3(1.0));
#endif
    color.rgb *= baked_color;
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
#ifdef RW_ENHANCED
#ifndef RW_GARAGE
    shelter=roof_cover(world_position);
    IRRADIANCE=vec4(indoor_ambient.rgb,shelter);
    RADIANCE=vec4(indoor_ambient.rgb*.065,shelter);
#endif
#endif
#ifdef RW_ENHANCED
    ROUGHNESS = 0.85;
    SPECULAR = 0.2;
#ifdef RW_LEAF
    ROUGHNESS=0.88;
    BACKLIGHT=0.24*ALBEDO;
#endif
#ifdef RW_PAINT
    // Broad enamel highlight with a restrained second lobe at grazing angles.
    ROUGHNESS = .46;
    SPECULAR = .32;
    CLEARCOAT = .12;
    CLEARCOAT_ROUGHNESS = .39;
#ifdef RW_BODY_ATLAS
    vec2 art_uv = fract(vec2(UV.x, -UV.y));
    vec2 tile_uv = (finish_tile + clamp(art_uv,vec2(.5/256.0),vec2(255.5/256.0))) * .25;
    vec2 continuous_uv = vec2(UV.x, -UV.y) * .25;
    vec3 masks = textureGrad(vehicle_finishes,tile_uv,dFdx(continuous_uv),dFdy(continuous_uv)).rgb;
    float enamel = max(0.0,1.0-dot(masks,vec3(1.0)));
    ROUGHNESS = .46*enamel + dot(masks,vec3(.20,.27,.81));
    SPECULAR = .32*enamel + dot(masks,vec3(.50,.44,.19));
    CLEARCOAT *= enamel;
#endif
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
    float rim = (1.0-smoothstep(15.5,18.0,radius))*face;
    ROUGHNESS = mix(.84,.39,rim);
    SPECULAR = mix(.19,.41,rim);
    METALLIC = .55*rim;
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
    NORMAL = normalize(NORMAL + orientation*(tread_slope+.32*shoulder*radial));
    ROUGHNESS = mix(ROUGHNESS,.91,tread);
    // Keep the very dark authored rubber readable under local illumination.
    ALBEDO += vec3(.012,.013,.014)*(1.0-rim);
#endif
#endif
#ifdef RW_GLASS
    ROUGHNESS=.20;
    SPECULAR=.50;
#endif
#ifdef RW_LENS
    ROUGHNESS=.27;
    SPECULAR=.44;
#endif
#ifdef RW_VEHICLE_FINISH
    finish_f0 = .16*SPECULAR*SPECULAR;
    finish_coat = 0.0;
#ifdef RW_PAINT
    finish_coat = CLEARCOAT;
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
#ifdef RW_ENHANCED
    if (interior_lit) {
        vec3 n=normalize(mat3(INV_VIEW_MATRIX)*NORMAL);
#ifdef RW_GARAGE
        EMISSION+=ALBEDO*room_irradiance;
#else
        EMISSION+=ALBEDO*interior_irradiance(world_position,n);
#endif
#ifdef RW_ROOM_REFLECTION
        if (room_reflections) {
            vec3 reflected=reflect(-normalize(mat3(INV_VIEW_MATRIX)*VIEW),n);
            vec2 uv=vec2(atan(reflected.z,reflected.x)/(2.0*PI)+.5,acos(clamp(reflected.y,-1.0,1.0))/PI);
            // Custom radiance is incident specular light in Godot's forward shader.
            float f0=.16*SPECULAR*SPECULAR;
            float F=mix(f0,1.0,pow(1.0-max(dot(NORMAL,VIEW),0.0),5.0));
            RADIANCE=vec4(textureLod(interior_room,uv,ROUGHNESS*5.0).rgb*F,1.0);
        }
#endif
    }
#endif
#ifdef RW_ALPHA
    ALPHA = color.a;
#ifdef RW_ALPHA_SCISSOR
    ALPHA_SCISSOR_THRESHOLD = 0.001;
#endif
#endif
}

#ifdef RW_TRACK_LIGHT
void light() {
    float n_l=max(dot(NORMAL,LIGHT),0.0);
    float visibility=LIGHT_IS_DIRECTIONAL ? (1.0-shelter)*cloud_light : 1.0;
    vec3 incident=LIGHT_COLOR*ATTENUATION*visibility;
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
#ifdef RW_PAINT
    float coat=finish_coat*mix(.04,1.0,grazing);
    float coat_a2=pow(.39,4.0);
    float coat_d=n_h*n_h*(coat_a2-1.0)+1.0;
    SPECULAR_LIGHT+=incident*(n_l*SPECULAR_AMOUNT*coat*coat_a2/(PI*coat_d*coat_d*max(4.0*l_h*l_h,.001)));
    incident*=1.0-coat;
#endif
    DIFFUSE_LIGHT+=incident*diffuse;
#ifdef RW_LEAF
    DIFFUSE_LIGHT+=incident*(1.0/PI-diffuse)*.24*ALBEDO;
#endif
    float grazing_reflectance=1.0;
#ifdef RW_ROAD
#ifndef RW_ICE
    // Dust and aggregate spread glancing reflections over a broad lobe.
    grazing_reflectance=max(f0,1.0-ROUGHNESS);
#endif
#endif
    vec3 base_reflectance=vec3(f0);
#ifdef RW_WHEEL_ATLAS
    base_reflectance=mix(base_reflectance,ALBEDO,METALLIC);
    grazing_reflectance=mix(.40,1.0,METALLIC);
#endif
    vec3 fresnel=mix(base_reflectance,vec3(grazing_reflectance),grazing);
    SPECULAR_LIGHT+=incident*(n_l*SPECULAR_AMOUNT*fresnel*vis*a2/(PI*d*d));
}
#endif
