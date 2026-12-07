uniform bool station_skylight_enabled = false;
uniform sampler2D station_skylight_map : filter_linear, repeat_disable;
uniform vec4 station_skylight_bounds;
uniform vec3 station_skylight_sun;
uniform float station_skylight_top;
float station_daylight(vec3 p) {
    if (!station_skylight_enabled || station_skylight_sun.y<=.05) return 0.0;
    float height=station_skylight_top;
    vec4 aperture=vec4(0.0);
    for (int i=0;i<3;i++) {
        float t=(height-p.y)/station_skylight_sun.y;
        if (t<-.05 || t>32.0) return 0.0;
        vec2 uv=(p.xz+station_skylight_sun.xz*t-station_skylight_bounds.xy)/station_skylight_bounds.zw;
        if (any(lessThan(uv,vec2(0.0))) || any(greaterThanEqual(uv,vec2(1.0)))) return 0.0;
        aperture=textureLod(station_skylight_map,uv,0.0);
        height=aperture.g;
    }
    return aperture.r*aperture.b;
}
