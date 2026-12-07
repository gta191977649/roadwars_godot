shader_type spatial;
render_mode unshaded, blend_add, cull_disabled, depth_draw_never, depth_test_disabled, fog_disabled;

uniform sampler2D depth_tex : hint_depth_texture, repeat_disable, filter_nearest;
uniform vec3 sun_dir;
uniform vec3 sun_color : source_color;
uniform float sun_energy = 1.0;
uniform float solar_radius = .01;
uniform float glare_radius = .2;
uniform float intensity;
uniform int ray_samples = 48;
uniform float glare;
uniform float lens;
uniform float sun_aperture = 1.0;
uniform bool local_source = false;
uniform vec3 source_position;
uniform sampler2D aperture_map : filter_linear_mipmap, repeat_disable;
uniform vec4 aperture_bounds;
uniform float aperture_height;
uniform vec4 source_screen_bounds;
#include "cloud_layers.gdshaderinc"

// Directional source projection and cloud attenuation are constant over this draw.
// Evaluate them once per vertex instead of repeating the weather texture lookups per pixel.
varying flat vec4 projected_source;
varying flat float solar_cloud_visibility;
varying flat vec2 solar_radii;
varying flat vec2 solar_visibility;
varying float solar_integral;

float source_mask(vec2 uv, mat4 inverse_projection, mat4 inverse_view, mat4 view) {
    if (any(lessThan(uv,vec2(0.0))) || any(greaterThan(uv,vec2(1.0)))) return 0.0;
    float depth = textureLod(depth_tex,uv,0.0).r;
    if (!local_source) return step(depth,.000001);
    // A local skylight uses its real aperture plane rather than the far sky.
    // Geometry closer than the opening masks the source, including its grille.
    vec4 ray = inverse_projection*vec4(uv*2.0-1.0,1.0,1.0);
    vec3 direction = mat3(inverse_view)*(ray.xyz/ray.w);
    vec3 eye = inverse_view[3].xyz;
    if (abs(direction.y) < .00001) return 0.0;
    float t = (aperture_height-eye.y)/direction.y;
    if (t <= 0.0) return 0.0;
    vec3 point = eye+direction*t;
    vec2 mask_uv = (point.xz-aperture_bounds.xy)/aperture_bounds.zw;
    if (any(lessThan(mask_uv,vec2(0.0))) || any(greaterThan(mask_uv,vec2(1.0)))) return 0.0;
    vec4 hit = inverse_projection*vec4(uv*2.0-1.0,mix(CLIP_SPACE_FAR,1.0,depth),1.0);
    float opening_depth = -(view*vec4(point,1.0)).z;
    return step(opening_depth-.04,-hit.z/hit.w)*textureLod(aperture_map,mask_uv,1.0).r;
}

void vertex() {
    POSITION = vec4(local_source ? VERTEX.xy : VERTEX.xz, .5, 1.0);
    projected_source = PROJECTION_MATRIX * (local_source ? VIEW_MATRIX*vec4(source_position,1.0) : vec4(mat3(VIEW_MATRIX)*sun_dir,0.0));
    solar_cloud_visibility = local_source ? 1.0 : 1.0-cloud_opacity(INV_VIEW_MATRIX[3].xyz,sun_dir,trackview_clock ? trackview_seconds : TIME);

    float aspect = VIEWPORT_SIZE.x/VIEWPORT_SIZE.y;
    float disk_radius = max(tan(solar_radius)*abs(PROJECTION_MATRIX[1][1])*.5,2.0/VIEWPORT_SIZE.y);
    float source_radius = max(disk_radius*2.0,tan(glare_radius*.65)*abs(PROJECTION_MATRIX[1][1])*.5);
    solar_radii = vec2(disk_radius,source_radius);
    vec2 light_uv = projected_source.xy/max(projected_source.w,.001)*.5+.5;
    vec2 extent = vec2(source_radius/aspect,source_radius);
    solar_visibility = vec2(0.0);
    if (local_source) solar_visibility = vec2(1.0);
#if CURRENT_RENDERER != RENDERER_COMPATIBILITY
    else if (projected_source.w > 0.0 && sun_aperture > 0.0 && solar_cloud_visibility > 0.0
            && all(greaterThan(light_uv,-extent)) && all(lessThan(light_uv,1.0+extent))) {
        vec2 tap = vec2(disk_radius/aspect,disk_radius)*.65;
        float disk = 0.0;
        for (int j=0; j<9; j++) {
            vec2 offset = vec2(float(j%3-1),float(j/3-1))*tap;
            disk += step(textureLod(depth_tex,clamp(light_uv+offset,vec2(0.0),vec2(1.0)),0.0).r,.000001)/9.0;
        }
        disk *= sun_aperture*solar_cloud_visibility;
        vec2 edge = min(light_uv,1.0-light_uv);
        disk *= smoothstep(0.0,.025,min(edge.x,edge.y));
        float aperture = disk;
        if (intensity > 0.0 && aperture <= 0.0) {
            for (int j=0; j<9; j++) {
                vec2 offset = vec2(float(j%3-1),float(j/3-1))*extent*.65;
                aperture = max(aperture,source_mask(light_uv+offset,INV_PROJECTION_MATRIX,INV_VIEW_MATRIX,VIEW_MATRIX));
            }
        }
        solar_visibility = vec2(disk,aperture);
    }

    // Integrate only the low-frequency solar field on the cached native mesh.
    // Glare, disk visibility and scene depth remain full resolution.
    solar_integral = 0.0;
    if (!local_source && intensity > 0.0 && solar_visibility.y > 0.0) {
        vec2 receiver = VERTEX.xz*.5+.5;
        float radius = length((light_uv-receiver)*vec2(aspect,1.0));
        float start = clamp(1.0-source_radius/max(radius,.00001),0.0,.98);
        float span = .98-start;
        if (span > 0.0) {
            for (int i=0; i<ray_samples; i++) {
                float t = mix(start,.98,(float(i)+.5)/float(ray_samples));
                vec2 uv = mix(receiver,light_uv,t);
                float open_sky = 0.0;
                if (all(greaterThanEqual(uv,vec2(0.0))) && all(lessThanEqual(uv,vec2(1.0))))
                    open_sky = step(textureLod(depth_tex,uv,0.0).r,.000001);
                float u = (1.0-t)*radius/source_radius;
                float source = exp(-2.0*u*u)*(1.0-smoothstep(.75,1.0,u));
                solar_integral += open_sky*source*(span/.98)/float(ray_samples);
            }
        }
    }
#endif

}

void fragment() {
    vec4 projected = projected_source;
    // Godot's render projection and SCREEN_UV already share the backend's Y convention.
    vec2 light_uv = projected.xy/max(projected.w,.001)*.5+.5;
    vec2 delta = light_uv-SCREEN_UV;
    float aspect = VIEWPORT_SIZE.x/VIEWPORT_SIZE.y;
    float radius = length(delta*vec2(aspect,1.0));
    vec3 radiance = vec3(0.0);
    float disk_radius = solar_radii.x;
    float source_radius = solar_radii.y;
    vec2 source_extent = vec2(source_radius/aspect,source_radius);
    bool source_near_view = all(greaterThan(light_uv,-source_extent)) && all(lessThan(light_uv,1.0+source_extent));
    if (projected.w > 0.0 && (source_near_view || local_source)) {
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY
        // Integrate the actual solar disk, including partial visibility through foliage.
        vec2 tap = vec2(disk_radius/aspect,disk_radius)*.65;
        float disk = 0.0;
        for (int j=0; j<9; j++) {
            vec2 offset = vec2(float(j%3-1),float(j/3-1))*tap;
            disk += step(textureLod(depth_tex,clamp(light_uv+offset,vec2(0.0),vec2(1.0)),0.0).r,.000001)/9.0;
        }
        disk *= sun_aperture*solar_cloud_visibility;
        vec2 edge = min(light_uv,1.0-light_uv);
        disk *= smoothstep(0.0,.025,min(edge.x,edge.y));
        if (local_source) disk = 1.0;
        // A hidden disk can still have a visible scattering aperture around a ridge.
        // These conservative depth probes skip radial integration when the whole
        // emitting region is covered. The integration itself resolves its openings.
        float ray_aperture = disk;
        if (!local_source && intensity > 0.0 && sun_aperture > 0.0 && ray_aperture <= 0.0) {
            for (int j=0; j<9; j++) {
                vec2 offset = vec2(float(j%3-1),float(j/3-1))*source_extent*.65;
                ray_aperture = max(ray_aperture,source_mask(light_uv+offset,INV_PROJECTION_MATRIX,INV_VIEW_MATRIX,VIEW_MATRIX));
            }
        }
#else
        float disk = solar_visibility.x;
        float ray_aperture = solar_visibility.y;
#endif
        if (disk > 0.0 || (ray_aperture > 0.0 && solar_cloud_visibility > 0.0)) {
            vec4 view_position = INV_PROJECTION_MATRIX*vec4(SCREEN_UV*2.0-1.0,1.0,1.0);
            vec3 ray = normalize(mat3(INV_VIEW_MATRIX)*view_position.xyz);
            float angle = acos(clamp(dot(ray,sun_dir),-1.0,1.0));
            // Screen-space radial source integration, inspired by Qtan1's CC0 shader:
            // https://godotshaders.com/shader/screen-space-god-rays-godot-4-3/
            // Reuse the scene depth (including foliage cutouts) instead of rendering
            // the entire world again into an alpha-mask viewport.
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY
            float rays = 0.0;
            bool pixel_integral = true;
#else
            float rays = local_source ? 0.0 : solar_integral;
            bool pixel_integral = local_source;
#endif
            if (pixel_integral && intensity > 0.0 && ray_aperture > 0.0) {
                float jitter = fract(sin(dot(FRAGCOORD.xy,vec2(12.9898,78.233)))*43758.5453);
                // Spend the existing sample budget inside the broadened emitter,
                // rather than on the empty stretch between it and the receiver.
                float start = local_source ? 0.0 : clamp(1.0-source_radius/max(radius,.00001),0.0,.98);
                float end = .98;
                if (local_source) {
                    // Concentrate the same sample budget on the projected aperture.
                    // Uniform sampling of the whole ray misses a thin roof opening
                    // and produces either coarse bands or heavy dither noise.
                    vec2 safe_delta = mix(vec2(.000001),delta,greaterThan(abs(delta),vec2(.000001)));
                    vec2 a = (max(source_screen_bounds.xy,vec2(0.0))-SCREEN_UV)/safe_delta;
                    vec2 b = (min(source_screen_bounds.zw,vec2(1.0))-SCREEN_UV)/safe_delta;
                    vec2 enter = min(a,b), leave = max(a,b);
                    start = max(start,max(enter.x,enter.y));
                    end = min(end,min(leave.x,leave.y));
                }
                float span = max(0.0,end-start);
                for (int i=0; i<ray_samples; i++) {
                    float t = mix(start,end,(float(i)+jitter)/float(ray_samples));
                    vec2 uv = mix(SCREEN_UV,light_uv,t);
                    float open_sky = source_mask(uv,INV_PROJECTION_MATRIX,INV_VIEW_MATRIX,VIEW_MATRIX);
                    float source_u = (1.0-t)*radius/source_radius;
                    float source = local_source ? 1.0 : exp(-source_u*source_u*2.0)
                        *(1.0-smoothstep(.75,1.0,source_u));
                    rays += open_sky*source*(span/.98)/float(ray_samples);
                }
            }
            float core = 2.5*exp(-angle/max(.006,solar_radius*2.0));
            float corona = (local_source ? .65 : .32)*exp(-angle/(glare_radius*(local_source ? .35 : .28)));
            float veil = (local_source ? .16 : .045)*exp(-pow(angle/(glare_radius*(local_source ? 1.0 : .7)),2.0));
            float scatter = intensity*sun_energy*(local_source ? 10.0 : 1.8)*rays
                *exp(-(local_source ? 1.8 : 2.1)*radius)*solar_cloud_visibility
                *(local_source ? 1.0 : sun_aperture);
            if (!local_source) {
                // Geometry supplies the shafts' shape. A soft radiance shoulder
                // keeps the additive airlight translucent over cars and terrain,
                // including user profiles with high sun or shaft energy.
                scatter = scatter/(1.0+scatter/.12);
            }
            vec2 ghost = .5+(.5-light_uv)*.36;
            float ghost_radius = length((SCREEN_UV-ghost)*vec2(aspect,1.0));
            float broad_glare = glare*sun_energy*(corona+veil);
            if (!local_source) broad_glare = broad_glare/(1.0+broad_glare/.12);
            float strength = disk*(glare*sun_energy*core+broad_glare+lens*exp(-50.0*ghost_radius))+scatter;
            // A white-hot center grades into the track's solar colour. HDR bloom spreads
            // the brightest highlights; the broad veil also reaches foreground silhouettes.
            vec3 pigment = mix(sun_color,vec3(1.0),.38*exp(-angle/max(.008,solar_radius*2.5)));
            radiance = pigment*strength;
        }
    }
    // Unshaded additive output keeps radiance above one for the HDR glow pass.
    // Compatibility's additive path needs display-encoded light. Apply the same
    // conversion to soft solar and local rays so low radiance survives 8-bit output.
    if (OUTPUT_IS_SRGB) {
        radiance = mix(radiance*12.92,1.055*pow(max(radiance,vec3(0.0)),vec3(1.0/2.4))-.055,
                       greaterThan(radiance,vec3(.0031308)));
        // The 8-bit additive target has no HDR highlight shoulder. Keep solar
        // airlight within display headroom; the sky still supplies the sun disk.
        if (!local_source) radiance = radiance/(vec3(1.0)+radiance/.25);
    }
    ALBEDO = radiance;
    ALPHA = 1.0;
}
