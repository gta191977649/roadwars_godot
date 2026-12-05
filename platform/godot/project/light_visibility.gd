extends CompositorEffect

const SLOTS := 128
const GROUP := 32
const COMPUTE := """
#version 450
layout(local_size_x=32) in;
layout(set=0,binding=0) uniform sampler2D opaque_depth;
layout(set=0,binding=1, r32f) uniform image2D history;
layout(set=0,binding=2,std430) readonly buffer Sources { vec4 source[]; };
layout(push_constant,std430) uniform Frame { vec4 clip; } frame;
void main() {
    int i=int(gl_GlobalInvocationID.x);
    vec4 s=source[i];
    float old=imageLoad(history,ivec2(i,0)).r;
    float seen=0.0;
    if(s.w>0.0 && all(greaterThan(s.xy,vec2(0.0))) && all(lessThan(s.xy,vec2(1.0)))) {
        vec2 texel=1.0/vec2(textureSize(opaque_depth,0));
        for(int y=-1;y<=1;y++) for(int x=-1;x<=1;x++) {
            float z=textureLod(opaque_depth,s.xy+vec2(x,y)*texel*s.w,0.0).r;
            float depth=frame.clip.x*frame.clip.y/(frame.clip.x+z*(frame.clip.y-frame.clip.x));
            seen+=(s.z<0.0 ? float(z<0.000001) : smoothstep(-.08,.06,depth-s.z))/9.0;
        }
    }
    // Close immediately behind an opaque blocker; ease the reappearance of the halo.
    float value=min(seen,mix(old,seen,frame.clip.z));
    imageStore(history,ivec2(i,0),vec4(value));
}
"""
var texture := Texture2DRD.new()
var _rd: RenderingDevice
var _shader := RID()
var _pipeline := RID()
var _image := RID()
var _sampler := RID()
var _buffer := RID()
var _depth := RID()
var _bindings := RID()
var gpu_ms := -1.0
var _lock := Mutex.new()
var _samples := PackedByteArray()
var _clip := PackedByteArray()
var profile := "--vfx-profile" in OS.get_cmdline_user_args()

func _init():
    effect_callback_type = EFFECT_CALLBACK_TYPE_POST_OPAQUE
    access_resolved_depth = true
    RenderingServer.call_on_render_thread(_allocate)

func _allocate():
    _rd = RenderingServer.get_rendering_device()
    if not _rd: return
    var src := RDShaderSource.new()
    src.source_compute = COMPUTE
    var spirv := _rd.shader_compile_spirv_from_source(src)
    if not spirv.compile_error_compute.is_empty():
        push_error(spirv.compile_error_compute)
        return
    _shader = _rd.shader_create_from_spirv(spirv)
    _pipeline = _rd.compute_pipeline_create(_shader)
    var fmt := RDTextureFormat.new()
    fmt.width = SLOTS
    fmt.height = 1
    fmt.format = RenderingDevice.DATA_FORMAT_R32_SFLOAT
    fmt.usage_bits = RenderingDevice.TEXTURE_USAGE_SAMPLING_BIT | RenderingDevice.TEXTURE_USAGE_STORAGE_BIT
    if "--vfx-profile" in OS.get_cmdline_user_args(): fmt.usage_bits |= RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT
    var zero := PackedByteArray()
    zero.resize(SLOTS*4)
    _image = _rd.texture_create(fmt,RDTextureView.new(),[zero])
    texture.texture_rd_rid = _image
    _buffer = _rd.storage_buffer_create(SLOTS*16)
    _sampler = _rd.sampler_create(RDSamplerState.new())

func submit(values: PackedFloat32Array, near_plane: float, far_plane: float, delta: float):
    var clip := PackedFloat32Array([near_plane,far_plane,1.0-exp(-delta*14.0),0.0])
    _lock.lock()
    _samples = values.to_byte_array()
    _clip = clip.to_byte_array()
    _lock.unlock()

func _render_callback(_type: int, data: RenderData):
    if not _pipeline.is_valid(): return
    var buffers := data.get_render_scene_buffers() as RenderSceneBuffersRD
    if not buffers: return
    _lock.lock()
    var samples := _samples
    var clip := _clip
    _lock.unlock()
    if samples.is_empty(): return
    var depth := buffers.get_depth_layer(0)
    if not depth.is_valid(): return
    _rd.buffer_update(_buffer,0,samples.size(),samples)
    if _depth != depth or not _bindings.is_valid():
        _depth = depth
        var uniforms: Array[RDUniform] = []
        for binding in range(3):
            var u := RDUniform.new()
            u.binding = binding
            if binding == 0:
                u.uniform_type = RenderingDevice.UNIFORM_TYPE_SAMPLER_WITH_TEXTURE
                u.add_id(_sampler)
                u.add_id(depth)
            elif binding == 1:
                u.uniform_type = RenderingDevice.UNIFORM_TYPE_IMAGE
                u.add_id(_image)
            else:
                u.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER
                u.add_id(_buffer)
            uniforms.append(u)
        _bindings = UniformSetCacheRD.get_cache(_shader,0,uniforms)
    if profile:
        var start := -1
        for i in range(_rd.get_captured_timestamps_count()):
            var name_ := _rd.get_captured_timestamp_name(i)
            if name_ == "RoadWars light visibility begin":
                start = _rd.get_captured_timestamp_gpu_time(i)
            elif name_ == "RoadWars light visibility end" and start >= 0:
                _lock.lock()
                gpu_ms = float(_rd.get_captured_timestamp_gpu_time(i)-start)/1000000.0
                _lock.unlock()
    if profile: _rd.capture_timestamp("RoadWars light visibility begin")
    var list := _rd.compute_list_begin()
    _rd.compute_list_bind_compute_pipeline(list,_pipeline)
    _rd.compute_list_bind_uniform_set(list,_bindings,0)
    _rd.compute_list_set_push_constant(list,clip,clip.size())
    _rd.compute_list_dispatch(list,SLOTS/GROUP,1,1)
    _rd.compute_list_end()
    if profile: _rd.capture_timestamp("RoadWars light visibility end")

func last_gpu_ms() -> float:
    _lock.lock()
    var result := gpu_ms
    _lock.unlock()
    return result

func release():
    enabled = false
    RenderingServer.call_on_render_thread(_release_rd)

func _release_rd():
    if not _rd: return
    texture.texture_rd_rid = RID()
    # The shader owns its dependent pipeline and cached uniform sets.
    for rid in [_shader,_sampler,_buffer,_image]:
        if rid.is_valid(): _rd.free_rid(rid)
    _pipeline = RID()
    _shader = RID()
