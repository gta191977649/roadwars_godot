// Shared structural variants, independent of chassis geometry and livery colour.
uniform bool vehicle_structure_enabled = false;
uniform float vehicle_structure_strength = .8;
uniform sampler2D vehicle_structure_normal : filter_linear_mipmap_anisotropic, repeat_disable;
uniform sampler2D vehicle_structure_orm : filter_linear_mipmap_anisotropic, repeat_disable;
uniform sampler2D vehicle_panel_normal : filter_linear_mipmap_anisotropic, repeat_disable;

vec2 vehicle_structure_uv(vec2 detail_uv, float kind) {
    vec2 tile = vec2(mod(kind,4.0),floor(kind/4.0));
    return (tile*256.0+32.0+fract(detail_uv)*192.0)/vec2(1024.0,768.0);
}

vec4 vehicle_structure_finish(vec2 detail_uv, float kind) {
    // Material channels are low-frequency; keep their mip footprint within the padded tile.
    return textureLod(vehicle_structure_orm,vehicle_structure_uv(detail_uv,kind),2.0);
}

vec3 vehicle_structure_detail(vec2 detail_uv, float kind) {
    vec2 scale = vec2(192.0/1024.0,192.0/768.0);
    vec3 detail = textureGrad(vehicle_structure_normal,vehicle_structure_uv(detail_uv,kind),
        dFdx(detail_uv)*scale,dFdy(detail_uv)*scale).rgb*2.0-1.0;
    detail.xy *= 1.0-smoothstep(.16,.55,length(fwidth(detail_uv)));
    return normalize(detail);
}

vec3 vehicle_apply_normal(vec3 normal, vec3 position, vec2 uv, vec3 detail, float strength) {
    vec3 dpdx = dFdx(position), dpdy = dFdy(position);
    vec2 duvdx = dFdx(uv), duvdy = dFdy(uv);
    vec3 tangent = cross(dpdy,normal)*duvdx.x+cross(normal,dpdx)*duvdy.x;
    vec3 bitangent = cross(dpdy,normal)*duvdx.y+cross(normal,dpdx)*duvdy.y;
    float scale = inversesqrt(max(max(dot(tangent,tangent),dot(bitangent,bitangent)),1e-12));
    // Generated OpenGL normal images have green-up; image UVs increase downwards.
    return normalize(normal*max(detail.z,.1)+strength*scale*
        (tangent*detail.x-bitangent*detail.y));
}

vec3 vehicle_panel_detail(vec2 uv) {
    vec2 art = vec2(uv.x,-uv.y);
    vec2 at = (finish_tile+clamp(fract(art),vec2(.5/256.0),vec2(255.5/256.0)))*.25;
    return textureGrad(vehicle_panel_normal,at,dFdx(art)*.25,dFdy(art)*.25).rgb*2.0-1.0;
}
