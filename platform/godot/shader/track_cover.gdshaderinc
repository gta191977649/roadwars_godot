uniform sampler2D cover_map : filter_linear, repeat_disable;
uniform vec4 cover_bounds;
uniform bool has_cover;
float roof_cover(vec3 p) {
    if (!has_cover) return 0.0;
    vec2 uv=(p.xz-cover_bounds.xy)*cover_bounds.zw;
    if (any(lessThan(uv,vec2(0.0))) || any(greaterThanEqual(uv,vec2(1.0)))) return 0.0;
    // Most fragments see open sky. One filtered lookup rejects four empty neighbours.
    if (textureLod(cover_map,uv,0.0).b <= .001) return 0.0;
    ivec2 size=textureSize(cover_map,0);
    vec2 at=uv*vec2(size)-.5;
    ivec2 base=ivec2(floor(at));
    vec2 f=fract(at);
    float result=0.0;
    for (int j=0;j<4;j++) {
        ivec2 offset=ivec2(j%2,j/2);
        vec4 span=texelFetch(cover_map,clamp(base+offset,ivec2(0),size-1),0);
        vec2 w=mix(1.0-f,f,vec2(offset));
        result+=w.x*w.y*span.b*smoothstep(span.r-1.5,span.r-.15,p.y)*
            (1.0-smoothstep(span.g-.35,span.g+.05,p.y));
    }
    return result;
}
