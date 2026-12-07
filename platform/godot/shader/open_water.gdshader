shader_type spatial;
render_mode cull_disabled, depth_draw_never, diffuse_burley, specular_schlick_ggx;

uniform sampler2D opaque_scene : hint_screen_texture, repeat_disable, filter_linear_mipmap;
uniform sampler2D opaque_depth : hint_depth_texture, repeat_disable, filter_nearest;
uniform vec4 water_response;
uniform vec4 water_body : source_color;
uniform float absorption_length;
uniform sampler2D reflected_scene : source_color, filter_linear, repeat_disable;
uniform bool mirror_active;
uniform sampler2D shore_field : repeat_disable, filter_linear;
uniform vec4 shore_bounds; // minimum XZ and inverse world size
global uniform float water_mirror_height;
uniform int water_detail = 1;
uniform float water_seconds;
#ifndef RW_CASCADE
uniform int wake_count;
uniform vec4 wake_points[48]; // world XZ, race time, strength
uniform vec4 wake_bounds; // min and max XZ of active ripples
#endif
varying vec3 surface_position;

// Use the same metre-scale swell for displacement and optical normals. Keep
// coarse stock shore triangles in place horizontally, including their shared edges.
vec3 wave(vec2 p, vec2 direction, float frequency, float height, float phase) {
    float angle = dot(p,direction)*frequency+phase;
    return vec3(direction*frequency*height*cos(angle),height*sin(angle));
}
vec3 swell(vec2 p, float t) {
    return wave(p,vec2(.94,.342),.43,.094,-.67*t)
         + wave(p,vec2(-.38,.925),.71,.049,-.83*t)
         + wave(p,vec2(.68,-.733),1.16,.015,1.07*t);
}
void vertex() {
    surface_position = (MODEL_MATRIX*vec4(VERTEX,1.0)).xyz;
#ifndef RW_CASCADE
    float h = swell(surface_position.xz*water_response.x,water_seconds*water_response.w).z;
    VERTEX += inverse(mat3(MODEL_MATRIX))*vec3(0.0,h,0.0);
    surface_position.y += h;
#endif
}

vec3 view_point(vec2 uv, float depth, mat4 inv_proj) {
    vec4 p = inv_proj*vec4(uv*2.0-1.0,mix(CLIP_SPACE_FAR,1.0,depth),1.0);
    return p.xyz/max(p.w,.00001);
}
// Integer cell keys keep the interpolated current continuous across tile borders.
float water_noise(vec2 p) {
    vec2 cell = floor(p);
    vec2 f = fract(p);
    f = f*f*(3.0-2.0*f);
    vec4 key = dot(cell,vec2(19.0,53.0))+vec4(0.0,19.0,53.0,72.0);
    vec4 n = fract(sin(mod(key,TAU))*4375.545);
    return mix(mix(n.x,n.y,f.x),mix(n.z,n.w,f.x),f.y);
}

void fragment() {
#ifdef RW_CASCADE
    // The curtain crosses the upper Badlands pool at 32.8 m. Falling ribbons
    // break into aerated sheets where they enter the pool.
    vec3 pos = surface_position;
    float fall = pos.y + water_seconds*8.5;
    vec2 across = pos.xz;
    float split = water_noise(across*.21+vec2(.07*water_seconds,0.0));
    float strand = pos.x+.55*split+.19*water_noise(vec2(pos.x*.64,fall*.38));
    vec2 flow = vec2(strand,fall);
    float sheet = water_noise(flow*vec2(.46,.16));
    float wisps = water_noise(flow*vec2(2.0,.47)+vec2(1.7,.13*water_seconds));
    float fine = water_noise(flow*vec2(4.3,.76));
    float turbulence = water_noise(across*.75+vec2(fall*.71,-fall*.43));
    float foot = exp(-abs(pos.y-32.8)*.35);
    float filaments = water_noise(flow*vec2(10.0,1.8)+vec2(fine*1.65,0.0));
    float air = .22*sheet+.29*wisps+.27*fine+.22*filaments;
    float foam = smoothstep(.30,.79,air+foot*.28*turbulence);
    float glint = smoothstep(.64,.91,wisps*.61+fine*.39)*(1.0-foam);
    vec3 clear_water = mix(water_body.rgb,vec3(.10,.21,.17),sheet*.70);
    // Aerated water scatters cool skylight even in the copper-coloured cavern.
    ALBEDO = mix(clear_water,vec3(.53,.63,.59),foam)*.24;
    EMISSION = mix(vec3(.027,.060,.056),vec3(.43,.52,.48),foam)
             + glint*vec3(.06,.08,.08);
    ROUGHNESS = mix(.24,.73,foam);
    SPECULAR = .16;
    ALPHA = clamp(.36+.22*sheet+.35*foam+.12*foot,.3,.97);
#else
    float t = water_seconds*water_response.w;
    vec2 p = surface_position.xz*water_response.x;
    vec3 plane_n = vec3(0.0,1.0,0.0);
    vec2 wind = vec2(water_noise(p*.26+vec2(.08*t,2.1)),water_noise(p*.32-vec2(4.6,.07*t)));
    vec2 bent = p + 3.8*wind;
    float gust = .30+.95*water_noise(.18*p+vec2(2.3,-.06*t));
    vec2 slope = swell(bent,t).xy*gust;
    float footprint = max(length(dFdx(p)),length(dFdy(p)));
    float ripple = 1.0-smoothstep(.11,.63,footprint);
    if (water_detail > 0) {
        vec2 q = bent+.24*vec2(sin(1.51*p.y-t),sin(1.18*p.x+.7*t));
        slope += gust*ripple*(wave(q,vec2(.89,-.456),2.6,.010,-1.35*t).xy
                       + wave(q,vec2(.22,.975),3.8,.004,1.5*t).xy);
        if (water_detail == 2)
            slope += ripple*ripple*wave(q,vec2(-.83,.558),5.5,.002,-1.72*t).xy;
    }
    float wake_foam = 0.0;
    vec2 wake_slope = vec2(0.0);
    vec2 here = surface_position.xz;
    if (wake_count>0 && all(greaterThan(here,wake_bounds.xy)) && all(lessThan(here,wake_bounds.zw))) {
        for (int i=0; i<wake_count; ++i) {
            vec4 event = wake_points[i];
            vec2 delta = here-event.xy;
            float age = max(0.0,water_seconds-event.z);
            float radius = .16+age*1.85;
            if (dot(delta,delta)>(radius+.55)*(radius+.55)) continue;
            float dist = length(delta);
            float crest = dist-radius;
            float envelope = exp(-crest*crest/(.025+.025*age))*event.w*(1.0-smoothstep(.15,1.6,age));
            wake_slope += delta/max(.05,dist)*sin(crest*13.0)*envelope*.23;
            wake_foam = max(wake_foam,envelope*(.26+.74*exp(-age*4.0)));
        }
    }
    vec3 perturbation = vec3(-slope.x,0.0,-slope.y)*(water_response.y*9.0);
    perturbation.xz -= wake_slope;
    NORMAL = normalize(mat3(VIEW_MATRIX)*(plane_n+perturbation-plane_n*dot(plane_n,perturbation)));
    float nv = clamp(dot(NORMAL,VIEW),0.0,1.0);
    float fresnel = .0204+.9796*pow(1.0-nv,5.0);
    float d = textureLod(opaque_depth,SCREEN_UV,0.0).r;
    vec3 bed = view_point(SCREEN_UV,d,INV_PROJECTION_MATRIX);
    float path = d>0.000001 ? max(0.0,length(bed)-length(VERTEX)) : 1000.0;
    float water_depth = d>0.000001 ? max(0.0,dot(mat3(INV_VIEW_MATRIX)*(VERTEX-bed),plane_n)) : 1000.0;
    float contact = 1.0-smoothstep(.04,.84,water_depth);
    float coverage = smoothstep(.0,.16,water_depth);
    vec3 bank_colour = vec3(0.0);
    float bank_blend = 0.0;
    float bank = 6.0;
#ifndef RW_CASCADE
    if (shore_bounds.z>0.0) {
        vec3 field = texture(shore_field,(surface_position.xz-shore_bounds.xy)*shore_bounds.zw).rgb;
        bank = field.b*6.0;
        float tidal_edge = 1.0-smoothstep(.05,1.45+.55*wind.x,bank);
#ifdef RW_BEACH
        // The near bank can lie outside the viewport. Continue its wet sediment
        // through the screen edge, with world-space silt variation.
        vec3 wet_sediment = vec3(.17,.089,.046)*(.74+.40*water_noise(p*1.6));
        bank_colour = wet_sediment;
        bank_blend = tidal_edge;
        contact = max(contact,tidal_edge);
#endif
        if (tidal_edge>.0) {
            vec2 outward = field.rg*2.0-1.0;
            vec3 lip = surface_position+vec3(outward.x,0.0,outward.y)*(bank+.75);
            vec4 bank_clip = PROJECTION_MATRIX*VIEW_MATRIX*vec4(lip,1.0);
            vec2 bank_uv = .5+.5*bank_clip.xy/max(.001,bank_clip.w);
            if (all(greaterThan(bank_uv,vec2(.001))) && all(lessThan(bank_uv,vec2(.999)))) {
                float bd = textureLod(opaque_depth,bank_uv,0.0).r;
                vec3 land = (INV_VIEW_MATRIX*vec4(view_point(bank_uv,bd,INV_PROJECTION_MATRIX),1.0)).xyz;
                vec2 border = min(bank_uv,1.0-bank_uv);
                float valid = smoothstep(.003,.05,min(border.x,border.y))*float(bd>.000001)
                            *(1.0-smoothstep(1.8,5.0,distance(land,lip)));
                vec3 soil = textureLod(opaque_scene,bank_uv,3.4).rgb;
#ifdef RW_BEACH
                bank_colour = mix(wet_sediment,soil,valid*.7);
#else
                bank_blend = tidal_edge*valid;
                bank_colour = soil;
#endif
                contact = max(contact,bank_blend);
            }
        }
    }
#endif
    vec3 refracted = refract(-VIEW,NORMAL,1.0/1.333);
    vec3 probe = VERTEX + refracted*min(path,3.5);
    vec4 clip = PROJECTION_MATRIX*vec4(probe,1.0);
    vec2 uv = clamp(.5+.5*clip.xy/max(clip.w,.001),vec2(.001),vec2(.999));
    float sample_d = textureLod(opaque_depth,uv,0.0).r;
    vec3 sample_pos = view_point(uv,sample_d,INV_PROJECTION_MATRIX);
    if (dot(mat3(INV_VIEW_MATRIX)*(sample_pos-VERTEX),plane_n)>-.015 || sample_d<=.000001)
        uv = SCREEN_UV;
    vec3 transmittance = exp(-min(path,100.0)*vec3(1.38,.82,.91)/absorption_length);
    vec3 through = textureLod(opaque_scene,uv,0.0).rgb*transmittance;
    float lace = water_noise(bent*1.6+vec2(.12*t,-.27*t));
    vec3 body = water_body.rgb;
    // Where the stock mesh has no submerged terrain, infer a shelf from the
    // bank distance. Sample sediment at the refracted footprint below the sheet.
    vec2 basin = surface_position.xz;
    float shelf = smoothstep(0.0,6.0,bank);
    float relief = .68*water_noise(basin*.052)+.32*water_noise(basin*.127+vec2(8.3,-3.8));
    float floor_depth = absorption_length*mix(.16,.65+2.65*smoothstep(.26,.75,relief),shelf);
    float water_column = min(water_depth,floor_depth);
    vec3 ray_world = mat3(INV_VIEW_MATRIX)*refracted;
    vec2 floor_xz = basin + ray_world.xz*water_column/max(.35,-ray_world.y);
    float silt = .66*water_noise(floor_xz*.36)+.34*water_noise(floor_xz*1.37);
    vec3 sediment = mix(vec3(.16,.13,.083),water_body.rgb*1.5,.45)*mix(.48,1.56,silt);
    // Refracted daylight breaks up light on the shelf and disappears with depth.
    float sun_patch = water_noise(floor_xz*.48+vec2(.09*t,-.05*t));
    sediment *= 1.0+.26*smoothstep(.52,.85,sun_patch);
    float optical_path = water_column/max(.35,-ray_world.y);
    transmittance = exp(-optical_path*vec3(1.48,.90,.99)/absorption_length);
    float mapped_bed = 1.0-smoothstep(.78*floor_depth,1.08*floor_depth,water_depth);
    through = mix(sediment,textureLod(opaque_scene,uv,0.0).rgb,mapped_bed)*transmittance;
    body *= mix(1.50,.64,smoothstep(.0,2.8,water_column/absorption_length));
    float shore = (1.0-smoothstep(.02,.47,water_depth)) * smoothstep(.44,.77,lace);
#ifdef RW_BEACH
    float wash = .4+.20*sin(.65*t+4.7*wind.y)+.45*wind.x;
    float breaker = exp(-pow((bank-wash)/.49,2.0));
    shore = max(shore,breaker*smoothstep(.40,.77,lace)*.36);
#endif
#ifdef RW_FALL_POOL
    // Stock curtain intersects this pool along X at Z=43.3 m.
    float impact = abs(surface_position.z-43.3);
    float span = smoothstep(210.6,214.0,here.x)*(1.0-smoothstep(275.0,278.3,here.x));
    float churn = water_noise(vec2(here.x*.76+wind.y,impact*.83-water_seconds*1.4));
    float plume = exp(-impact/(1.3+2.6*churn))*span*(1.0-smoothstep(.35,.7,abs(surface_position.y-32.8)));
    shore = max(shore,plume*smoothstep(.18,.72,churn)*.90);
#endif
    shore = max(shore,wake_foam);
    ALBEDO = mix(body*(1.0-transmittance),vec3(.61,.67,.62),shore*.49);
    EMISSION = through*(1.0-fresnel)*(1.0-shore*.65);
    ROUGHNESS = clamp(water_response.z*.62 + .12*(1.0-ripple) + shore*.23,.10,.57);
    SPECULAR = .357;
    // Diffuse underwater light keeps the pigment legible beneath bright sky reflections.
    EMISSION += body*(1.0-transmittance)*.48;

    // Reflected opaque shore geometry blends into the track sky radiance at
    // the screen border. Reject samples in front of the start of the ray.
    if (mirror_active && abs(surface_position.y-water_mirror_height)<.65) {
        vec3 flat_normal = mat3(VIEW_MATRIX)*plane_n;
        vec2 offset = (NORMAL-flat_normal).xy * .052*(1.0-.75*contact);
        vec2 mirror_uv = vec2(1.0-SCREEN_UV.x,SCREEN_UV.y)+offset*vec2(-1.0,-1.0);
        vec2 blur = vec2(1.0)/vec2(textureSize(reflected_scene,0))*(1.0+4.0*ROUGHNESS);
        vec3 scene = texture(reflected_scene,mirror_uv).rgb*.36;
        scene += .16*(texture(reflected_scene,mirror_uv+blur).rgb
                    + texture(reflected_scene,mirror_uv-blur).rgb
                    + texture(reflected_scene,mirror_uv+vec2(blur.x,-blur.y)).rgb
                    + texture(reflected_scene,mirror_uv+vec2(-blur.x,blur.y)).rgb);
        scene /= 1.0+.85*dot(scene,vec3(.2126,.7152,.0722));
        float weight = (.022+.38*pow(1.0-nv,4.5))*(1.0-.84*contact)*(1.0-shore*.62);
        ALBEDO *= 1.0-weight;
        EMISSION = EMISSION*(1.0-weight)+scene*weight;
        RADIANCE = vec4(vec3(0.0),1.0);
    } else if (water_detail > 0 && fresnel>.025) {
        vec3 heading = reflect(-VIEW,NORMAL);
        float travel = .18;
        float stride = .24;
        float previous_gap = -1.0;
        float previous_travel = 0.0;
        for (int i=0; i<20; ++i) {
            if (water_detail==1 && i>=13) break;
            vec3 point = VERTEX+heading*travel;
            if (point.z>-.1) break;
            vec4 projected = PROJECTION_MATRIX*vec4(point,1.0);
            vec2 tap = .5+.5*projected.xy/projected.w;
            vec2 border = min(tap,vec2(1.0)-tap);
            if (min(border.x,border.y)<.002) break;
            float tap_d = textureLod(opaque_depth,tap,0.0).r;
            vec3 hit = view_point(tap,tap_d,INV_PROJECTION_MATRIX);
            float gap = hit.z-point.z;
            if (tap_d>.000001 && previous_gap<0.0 && gap>=0.0) {
                // Refine the crossing before sampling the bank. Long strides at
                // grazing angles otherwise flicker between terrain and sky.
                float lo = previous_travel;
                float hi = travel;
                for (int j=0; j<4; ++j) {
                    float mid = .5*(lo+hi);
                    vec3 probe_point = VERTEX+mid*heading;
                    vec4 proj = PROJECTION_MATRIX*vec4(probe_point,1.0);
                    vec2 probe_uv = .5+.5*proj.xy/proj.w;
                    float depth = textureLod(opaque_depth,probe_uv,0.0).r;
                    vec3 scene_point = view_point(probe_uv,depth,INV_PROJECTION_MATRIX);
                    if (depth>.000001 && scene_point.z>=probe_point.z) {
                        hi = mid;
                        hit = scene_point;
                        tap = probe_uv;
                    } else {
                        lo = mid;
                    }
                }
                float hit_height = dot(mat3(INV_VIEW_MATRIX)*(hit-VERTEX),plane_n);
                float miss = abs(hit.z-(VERTEX.z+hi*heading.z));
                float confidence = .60*smoothstep(.008,.12,min(border.x,border.y))*(1.0-shore)
                                 * smoothstep(.02,.55,hit_height)*(1.0-smoothstep(.08,.75,miss));
                RADIANCE = vec4(textureLod(opaque_scene,tap,2.0+ROUGHNESS*4.0).rgb,confidence);
                break;
            }
            previous_gap = gap;
            previous_travel = travel;
            travel += stride;
            stride *= 1.28;
        }
    }
    // Dry earth grades into wet sediment, then into the reflected open surface.
    ALBEDO *= 1.0-bank_blend;
    EMISSION = mix(EMISSION,bank_colour*mix(vec3(.73,.82,.82),vec3(.96),bank_blend),bank_blend);
    EMISSION += vec3(.13,.21,.20)*wake_foam;
    ALPHA = max(mix(coverage,1.0,bank_blend),wake_foam*.75);
#endif
}
