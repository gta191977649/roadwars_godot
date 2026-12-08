shader_type spatial;
render_mode depth_draw_opaque, cull_disabled, diffuse_burley, specular_schlick_ggx;

#include "vehicle_finish.gdshaderinc"
#include "vehicle_structure.gdshaderinc"
#include "track_cover.gdshaderinc"
#include "station_daylight.gdshaderinc"
#include "cloud_layers.gdshaderinc"
uniform bool vehicle_track_glass = false;
uniform vec4 indoor_ambient : source_color;
uniform vec3 weather_sun;
uniform float cloud_shadow_strength;
varying vec3 world_position;
varying float shelter;
varying float cloud_light;
uniform sampler2D diffuse_map : source_color, repeat_enable, filter_linear_mipmap_anisotropic;
uniform bool whole_glass = false;
uniform float coverage_scale = 1.0;
uniform float vertex_alpha_override = -1.0;
uniform float alpha_cutoff = 0.0;

void vertex() {
    world_position = (MODEL_MATRIX*vec4(VERTEX,1.0)).xyz;
    cloud_light = 1.0;
    if (vehicle_track_glass && cloud_shadow_strength>0.0)
        cloud_light -= cloud_shadow_strength*cloud_opacity(world_position,weather_sun,
            trackview_clock ? trackview_seconds : TIME);
}

void fragment() {
    vec4 pigment = texture(diffuse_map,UV);
    float coverage = pigment.a*(vertex_alpha_override>=0.0 ? vertex_alpha_override : COLOR.a)*coverage_scale;
    if (coverage <= alpha_cutoff) discard;
    float pane = whole_glass ? 1.0 : vehicle_body_finish(UV).r;
    if (pane < .5) discard;
    // Smoked glass blocks the background and softly reflects the existing sky cubemap.
    ALBEDO = mix(pigment.rgb*.10,vec3(.006,.008,.010),.75);
    ROUGHNESS = .13;
    SPECULAR = .50;
    METALLIC = 0.0;
    if (vehicle_structure_enabled) {
        vec2 detail_uv = vec2(UV.x,-UV.y)*16.0;
        ROUGHNESS = vehicle_structure_finish(detail_uv,8.0).g;
        NORMAL = vehicle_apply_normal(NORMAL,VERTEX,detail_uv,
            vehicle_structure_detail(detail_uv,8.0),vehicle_structure_strength*.4);
    }
    float glass_edge = pow(1.0-clamp(dot(NORMAL,VIEW),0.0,1.0),3.0);
    float sky_rejection = mix(.82,.95,glass_edge);
    RADIANCE = vec4(vec3(0.0),sky_rejection);
    shelter = 0.0;
    if (vehicle_track_glass) {
        shelter = roof_cover(world_position)*(1.0-station_daylight(world_position));
        // A roof blocks both the direct sun lobe and the outdoor sky fallback.
        IRRADIANCE = vec4(indoor_ambient.rgb,shelter);
        RADIANCE = vec4(indoor_ambient.rgb*.065,mix(sky_rejection,1.0,shelter));
    }
}

void light() {
    vec3 incident = LIGHT_COLOR*ATTENUATION;
    if (LIGHT_IS_DIRECTIONAL) incident *= (1.0-shelter)*cloud_light;
    float n_l = max(dot(NORMAL,LIGHT),0.0);
    DIFFUSE_LIGHT += incident*n_l/PI;
    vec3 h = normalize(VIEW+LIGHT);
    float n_h = max(dot(NORMAL,h),0.0), n_v = max(dot(NORMAL,VIEW),.001);
    float l_h = clamp(dot(LIGHT,h),0.0,1.0);
    float a2 = max(pow(ROUGHNESS,4.0),.0001);
    float d = n_h*n_h*(a2-1.0)+1.0;
    float vis = .5/max(n_l*sqrt(a2+(1.0-a2)*n_v*n_v)+n_v*sqrt(a2+(1.0-a2)*n_l*n_l),.001);
    float fresnel = mix(.04,1.0,pow(1.0-l_h,5.0));
    float energy = LIGHT_IS_DIRECTIONAL ? vehicle_directional_specular : 1.0;
    SPECULAR_LIGHT += incident*(energy*n_l*SPECULAR_AMOUNT*fresnel*vis*a2/(PI*d*d));
}
