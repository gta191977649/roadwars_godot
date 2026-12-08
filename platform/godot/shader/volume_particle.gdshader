shader_type spatial;
// Render the exit face even when the camera is inside. The sampled scene depth clips
// the integration interval, including opaque objects inside the bounding box.
render_mode cull_front, depth_draw_never, depth_test_disabled, specular_disabled;
uniform sampler2D scene_depth : hint_depth_texture, filter_nearest, repeat_disable;
uniform sampler2D density_noise : filter_linear, repeat_enable;
uniform sampler2D original_texture : source_color, filter_linear_mipmap, repeat_disable;
uniform vec2 atlas_v;
uniform vec2 plume_wind;
uniform int volume_steps = 9;
uniform float contact_fade = 0.35;
uniform float scatter_strength = 1.0;
uniform float particle_range = 170.0;
uniform bool froxel_smoke = false;
#include "track_cover.gdshaderinc"

varying flat vec3 center;
varying flat vec3 radius;
varying flat int medium;
varying flat vec3 pigment;
varying flat float flame_seed;
varying flat float draft;
varying flat float jet_time;
varying flat float life;
varying flat float shelter;
varying flat float range_fade;
varying flat vec3 axis_x;
varying flat vec3 axis_z;
varying float transmission_to_light;

float noise3(vec3 p) {
    vec3 cell = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec2 uv = (cell.xz + vec2(37.0,17.0)*cell.y + f.xz + 0.5) / 256.0;
    return mix(textureLod(density_noise, uv, 0.0).r,
               textureLod(density_noise, uv + vec2(37.0,17.0)/256.0, 0.0).r, f.y);
}

// Primitive of the radial quartic density, in normalized chord coordinates.
float smoke_integral(float u) {
    float u2 = u*u;
    return u*(1.0-u2*(2.0/3.0-u2/5.0));
}

void vertex() {
    center = MODEL_MATRIX[3].xyz;
    axis_x = normalize(MODEL_MATRIX[0].xyz);
    float stretch = length(MODEL_MATRIX[2].xyz);
    axis_z = MODEL_MATRIX[2].xyz/stretch;
    medium = int(floor(INSTANCE_CUSTOM.w * 0.5));
#ifdef RW_TIRE
    if (medium == 0) medium = 1;
#endif
    flame_seed = fract(INSTANCE_CUSTOM.y * .618034) * 6.283185;
    jet_time = INSTANCE_CUSTOM.y;
    draft = medium == 8 ? INSTANCE_CUSTOM.z : 0.0;
    float size = INSTANCE_CUSTOM.x;
    if (mod(INSTANCE_CUSTOM.w, 2.0) > 0.5 && size > 0.0) {
        int slot = int(INSTANCE_CUSTOM.z);
        vec4 ab = slot_triangle_ab[slot];
        vec2 c = slot_triangle_c[slot].xy;
        size = max(0.04, length(max(max(ab.xy, ab.zw), c) - min(min(ab.xy, ab.zw), c)) * 0.70);
    }
    life = clamp(COLOR.a,0.0,1.0);
    float age = 1.0-life;
    bool aerosol = medium == 1 || medium == 2 || medium == 6 || medium == 9;
    radius = vec3(.21,.34,.21);
    if (medium == 9) {
        radius = mix(vec3(.26,.30,.30),vec3(.79,.74,.88),age);
        center.xz += plume_wind*age*age*.28;
    } else if (aerosol) {
        // Each puff stays at its emission point in the world. Dust spreads along
        // the ground, tire smoke rolls up, and soot rises in a narrower column.
        vec3 young = medium == 6 ? vec3(.28,.12,.28) : vec3(.25,.20,.25);
        vec3 old = medium == 6 ? vec3(1.47,.43,1.47) :
                   medium == 2 ? vec3(.95,1.16,.95) : vec3(1.20,.88,1.20);
        radius = mix(young,old,smoothstep(0.0,1.0,age));
        center.xz += plume_wind*age*age*.38;
        center.y += size*(medium == 6 ? .13 : medium == 2 ? .54 : .34)*age;
    } else if (medium == 8) {
        radius = vec3(.66, mix(.58,.37,draft), mix(.69,.95,draft)) * mix(1.0,.80,age);
        center += axis_z * (.14 + .31*age) * draft;
        center.y += size * radius.y * .38;
    } else if (medium == 3) {
        radius = vec3(.45,.83,.45)*mix(1.05,.65,age);
    } else if (medium == 4) {
        radius = vec3(.195,.165,1.07);
        center += axis_z * (.83*size) * radius.z;
    } else if (medium == 5 || medium == 7) {
        radius = vec3(medium == 7 ? .69 : .36)*mix(.78,1.20,age);
    }
    radius *= max(size,.001);
    if (medium != 4) center.y += radius.y * (aerosol ? .55 : .18);

    // The centroid lies inside the same authored triangle as the Original draw.
    // A coarse mip averages its halo and core without displaying the atlas as a quad.
    int frame = clamp(int(INSTANCE_CUSTOM.y),0,3);
    float u = (.391/3.0)*float(1+frame%2) + .391*float(frame/2);
    float v = mix(atlas_v.x,atlas_v.y,frame%2==0 ? .667 : .333);
    float lod = max(0.0,log2(float(textureSize(original_texture,0).x)*.075));
    vec3 sample_colour = textureLod(original_texture,vec2(u,v),lod).rgb;
    pigment = sample_colour/max(.001,max(sample_colour.r,max(sample_colour.g,sample_colour.b)));
    float distance_to_eye = distance(center, INV_VIEW_MATRIX[3].xyz);
    range_fade = 1.0 - smoothstep(particle_range*0.78, particle_range, distance_to_eye);
    shelter = size > 0.0 ? roof_cover(center) : 0.0;
    mat3 axes = mat3(axis_x,cross(axis_z,axis_x),axis_z);
    VERTEX = (transpose(axes)*(center-MODEL_MATRIX[3].xyz) + VERTEX*radius)/vec3(1.0,1.0,stretch);
    if (size <= 0.0 || life <= 0.0 || range_fade == 0.0 || (froxel_smoke && aerosol)) VERTEX = vec3(0.0);
}

// Cross-sections of three unequal flame sheets. Erosion opens gaps between
// their curling tips while the roots share a low bed of hot gas over the hood.
float engine_density(vec3 q, float age) {
    float h = q.y*.5+.5;
    vec3 flow = q*vec3(3.2,3.6,3.2) + vec3(flame_seed, -age*3.4, flame_seed*.56);
    float roll = noise3(flow);
    float wrinkle = noise3(flow*2.13+vec3(3.8,-age,1.7));
    vec2 p = q.xz - vec2(.21*sin(flame_seed+h*5.8+age*2.8),
                          draft*.69 + .18*cos(flame_seed+h*5.3)) * h;
    p += vec2(roll-.5,wrinkle-.5) * (.22+.27*h);
    float width = mix(.52,.13,h);
    float a = length((p-vec2(-.34,-.20))*vec2(1.0,.83)) / width + h*.33;
    float b = length((p-vec2(.28,-.12))*vec2(.90,1.0)) / width + h*.54;
    float c = length((p-vec2(.04,.40))*vec2(.88,1.0)) / width + h*.18;
    float sheet = 1.0-smoothstep(.38,1.14,min(a,min(b,c)));
    float breakup = smoothstep(.18,.58,roll*.65+wrinkle*.35 + .24 - h*.36);
    return sheet * breakup * smoothstep(0.0,.22,1.0-dot(q,q));
}

// Return gas density and temperature in nozzle space. Only the outer mixing
// layer and tail meander. The bright inner jet stays attached as the car turns.
vec2 nitrous_sample(vec3 q) {
    float z = q.z*.5+.5;
    float roll = noise3(vec3(q.xy*2.8+3.0, z*8.0-jet_time*12.0));
    float wave = z*z;
    vec2 offset = vec2(sin(9.0*z-jet_time*10.0),sin(13.0*z-jet_time*8.0+.8));
    vec2 cross_section = q.xy - wave*.23*offset;
    float width = mix(.57,.97,smoothstep(.02,.31,z))*(1.0-.80*smoothstep(.26,1.0,z));
    float radial = length(cross_section)/width;
    float fringe = radial + (roll-.5)*(.20+1.10*z);
    float neck = .51+.11*cos(28.0*z + .27*sin(jet_time*9.0));
    float core = (1.0-smoothstep(.08,neck,radial))*(1.0-smoothstep(.23,.88,z));
    float outer = (1.0-smoothstep(.26,1.0,fringe))*(1.0-smoothstep(.48,1.0,z));
    float density = (core*.74+outer*.39)*smoothstep(0.0,.10,1.0-dot(q,q));
    return vec2(density, core*(1.0-.38*z));
}

void fragment() {
    vec3 eye = INV_VIEW_MATRIX[3].xyz;
    vec3 view_ray = normalize(VERTEX);
    vec3 ray = mat3(INV_VIEW_MATRIX) * view_ray;
    mat3 axes = mat3(axis_x,cross(axis_z,axis_x),axis_z);
    vec3 ro = transpose(axes)*(eye-center)/radius;
    vec3 rd = transpose(axes)*ray/radius;
    float a = dot(rd,rd);
    // Closest approach avoids cancellation for small distant sparks.
    float closest = -dot(ro,rd)/a;
    vec3 perpendicular = ro + closest*rd;
    float chord = 1.0-dot(perpendicular,perpendicular);
    if (chord <= 0.0) discard;
    float half_length = sqrt(chord/a);
    float entry = max(0.0, closest-half_length);
    float leave = closest+half_length;
    float z = textureLod(scene_depth,SCREEN_UV,0.0).r;
    vec4 scene = INV_PROJECTION_MATRIX * vec4(SCREEN_UV*2.0-1.0, mix(CLIP_SPACE_FAR,1.0,z), 1.0);
    float obstacle = scene.z / (scene.w * view_ray.z);
    leave = min(leave,obstacle);
    if (entry >= leave) discard;

    bool aerosol = medium == 1 || medium == 2 || medium == 6 || medium == 9;
    float age = 1.0-life;
    // Expansion dilutes optical depth, even where several old puffs overlap.
    float opacity = range_fade*(aerosol ? life*life/(1.0+2.6*age) : life);
    if (medium == 9) opacity = range_fade*smoothstep(.07,.28,age)*life*life*1.36;
    if (medium == 8) opacity *= smoothstep(0.0,.40,life);
    if (medium == 4) opacity *= .86;
    float sample_opacity = opacity;
    float extinction = aerosol ? (medium == 2 ? 1.65 : medium == 6 ? .90 : 1.18) : 2.9;
    // Density is bounded by one for aerosols. Reject only rays whose maximum
    // possible alpha cannot survive the existing output cutoff.
    if (aerosol && (leave-entry)*extinction*opacity/max(radius.x,.001) < .003) discard;
    float projected_pixels = PROJECTION_MATRIX[1][1]*max(radius.x,max(radius.y,radius.z))*VIEWPORT_SIZE.y /
                             max(distance(eye,center),.001);
    int steps = medium == 0 ? 1 : (medium == 8 || medium == 4) ? max(12,volume_steps) : volume_steps;
    // Clip the sample count as well as the ray. A grazing or obstructed puff
    // needs fewer samples to retain the same spacing as a full diameter.
    if (aerosol) {
        // Thin old smoke and small projected lobes need fewer integration
        // samples. Keep the full budget for dense close smoke; fire is unchanged.
        float optical_budget = mix(.20,1.0,smoothstep(.04,.60,sample_opacity));
        steps = max(2,int(ceil(min(float(steps)*optical_budget,max(2.0,projected_pixels/18.0)))));
        float diameter_fraction = clamp((leave-entry)*sqrt(a)*0.5,0.0,1.0);
        steps = max(1,int(ceil(float(steps)*diameter_fraction)));
    }
    float ds = (leave-entry)/float(steps);
    float transmittance = 1.0;
    float weighted_depth = 0.0;
    float heat = 0.0;
    vec3 scatter_normal = vec3(0.0);
    vec3 origin = center*.52;
    if (aerosol && (sample_opacity < .015 || (volume_steps <= 9 && projected_pixels > 128.0))) {
        // At the end of the fade the fine eddies are subpixel in contrast, even
        // when the bounding box fills the screen. Integrate a smooth soft lobe
        // exactly over the depth-clipped chord instead of ray marching noise.
        float u0 = clamp((entry-closest)/half_length,-1.0,1.0);
        float u1 = clamp((leave-closest)/half_length,-1.0,1.0);
        float column = (smoke_integral(u1)-smoke_integral(u0))*chord*chord*half_length*1.12;
        float midpoint = (entry+leave)*.5;
        if (sample_opacity >= .015) {
            // Large nearby lobes dominate overdraw. Keep their organic density
            // field, but evaluate its projected column once rather than marching
            // the same screen region up to nine times. Cinematic retains the march.
            vec3 q = perpendicular+(midpoint-closest)*rd;
            vec3 flow = q*1.55+origin+vec3(.36,-1.25,.18)*age;
            float eddies = noise3(flow)*.66+noise3(flow*2.42+3.1)*.34;
            column *= .35+1.3*smoothstep(.15,.85,eddies);
        }
        if (contact_fade > 0.0)
            column *= smoothstep(0.0,min(contact_fade,radius.y),obstacle-midpoint);
        transmittance = exp(-column*extinction*opacity/max(radius.x,.001));
        float scatter = 1.0-transmittance;
        weighted_depth = midpoint*scatter;
        heat = .5*scatter;
        scatter_normal = (perpendicular+(midpoint-closest)*rd)/radius*scatter;
    } else {
    for (int i=0; i<steps; i++) {
        float t = entry + (float(i)+0.5)*ds;
        vec3 q = perpendicular + (t-closest)*rd;
        float edge = max(0.0, 1.0-dot(q,q));
        float density = edge;
        float temperature = 0.0;
        if (medium == 4) {
            vec2 gas = nitrous_sample(q);
            density = gas.x;
            temperature = gas.y;
        } else if (medium == 8) {
            density = engine_density(q, age);
        } else if (medium == 7) {
            float radial = length(q);
            density = smoothstep(.50,.79,radial)*(1.0-smoothstep(.80,1.0,radial));
        } else if (medium != 0) {
            vec3 flow = q*1.55 + origin + vec3(.36,-1.25,.18)*age;
            float detail = aerosol && sample_opacity < .02 ? .5 : noise3(flow*2.42+3.1);
            float eddies = noise3(flow)*.66 + detail*.34;
            density = edge*smoothstep(.05,.80,edge+(eddies-.5)*1.75);
            if (medium == 3) {
                float height = q.y*.5+.5;
                vec2 curl = vec2(eddies-.5,noise3(flow.yzx+2.7)-.5)*height*.7;
                float tongue = length(q.xz+curl)/mix(.94,.20,height);
                float torn = noise3(flow*3.3+vec3(0.0,-age*3.0,1.4));
                density *= (1.0-smoothstep(.26,1.0,tongue)) *
                    mix(1.0,smoothstep(.18,.64,torn+.20*edge),height);

            }
        }
        if (contact_fade > 0.0)
            density *= smoothstep(0.0,min(contact_fade,radius.y)*(medium == 8 ? .26 : 1.0),obstacle-t);
        float scatter = transmittance * (1.0-exp(-density*ds*extinction*opacity/max(radius.x,0.001)));
        weighted_depth += t*scatter;
        heat += (medium == 4 ? temperature : density)*scatter;
        scatter_normal += q/radius*scatter;
        transmittance -= scatter;
        if (transmittance < 0.025) break;
    }
    }
    ALPHA = 1.0-transmittance;
    if (ALPHA < 0.003) discard;
    LIGHT_VERTEX = view_ray * (weighted_depth/ALPHA);
    vec3 outward = mat3(VIEW_MATRIX)*axes*scatter_normal;
    NORMAL = length(outward)>0.0001 ? normalize(outward) : -view_ray;
    ROUGHNESS = 1.0;
    transmission_to_light = 0.40+0.60*transmittance;
    float core = clamp(heat/ALPHA,0.0,1.0);
    if (aerosol) {
        // Original per-contact RGB carries the track artist's dust or rubber colour.
        ALBEDO = max(COLOR.rgb,vec3(.018)) * (medium == 2 ? .51 : .76) * mix(1.0,.78,core);
    } else if (medium == 4) {
        vec3 blue = mix(vec3(.010,.09,1.55),vec3(.025,1.20,2.1),smoothstep(.015,.39,core));
        EMISSION = mix(blue,vec3(1.45,2.55,2.8),smoothstep(.38,.82,core));
        ALBEDO = vec3(.002,.007,.020);
    } else if (medium == 8) {
        float hot = smoothstep(.28,.93,core) * (.55+.45*life);
        vec3 amber = mix(vec3(.87,.065,.006), vec3(1.0,.43,.055), hot);
        EMISSION = amber * mix(1.30,2.25,hot);
        ALBEDO = vec3(.018,.007,.002);
    } else {
        // The original energy cells have a coloured halo around a small hot core.
        // Keep that hue through the scene's exposure and tonemapper.
        vec3 hot = mix(pigment,vec3(1.0),.025*core*core);
        if (medium == 3)
            hot = mix(vec3(.86,.095,.009),vec3(1.0,.72,.22),smoothstep(.10,.84,core));
        EMISSION = hot*COLOR.rgb*(medium == 3 ? 3.6 : 1.65);
        ALBEDO = .028*hot;
    }
}

void light() {
    float cosine = dot(LIGHT,-VIEW);
    float phase = 0.26+0.68*pow(max(cosine,0.0),3.0);
    // Attenuate incident light on the dense, far side of each lobe.
    float escape = exp(-(1.0-transmission_to_light)*(1.0-dot(NORMAL,LIGHT))*2.6);
    float visible = LIGHT_IS_DIRECTIONAL ? 1.0-shelter : 1.0;
    DIFFUSE_LIGHT += scatter_strength * escape * phase * visible * ATTENUATION * LIGHT_COLOR / PI;
}
