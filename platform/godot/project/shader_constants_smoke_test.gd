extends SceneTree

# Infrastructure-only regression: the Vulkan shader compiler must retain fractions.
func _initialize() -> void:
    call_deferred("run_test")

func run_test() -> void:
    var device := RenderingServer.create_local_rendering_device()
    if device == null:
        push_error("Local Vulkan rendering device is unavailable")
        quit(1)
        return
    var source := RDShaderSource.new()
    source.source_compute = """#version 450
layout(local_size_x=1, local_size_y=1, local_size_z=1) in;
layout(set=0, binding=0, std430) restrict buffer Output { float values[]; } result;
void main() { result.values[0] = 0.15; result.values[1] = 0.8; result.values[2] = 0.55; }
"""
    var spirv := device.shader_compile_spirv_from_source(source)
    if not spirv.compile_error_compute.is_empty():
        push_error(spirv.compile_error_compute)
        device.free()
        quit(1)
        return
    var shader := device.shader_create_from_spirv(spirv)
    var buffer := device.storage_buffer_create(12)
    var uniform := RDUniform.new()
    uniform.uniform_type = RenderingDevice.UNIFORM_TYPE_STORAGE_BUFFER
    uniform.binding = 0
    uniform.add_id(buffer)
    var uniforms := device.uniform_set_create([uniform], shader, 0)
    var pipeline := device.compute_pipeline_create(shader)
    var commands := device.compute_list_begin()
    device.compute_list_bind_compute_pipeline(commands, pipeline)
    device.compute_list_bind_uniform_set(commands, uniforms, 0)
    device.compute_list_dispatch(commands, 1, 1, 1)
    device.compute_list_end()
    device.submit()
    device.sync()
    var bytes := device.buffer_get_data(buffer)
    var expected := [0.15, 0.8, 0.55]
    var valid := bytes.size() == 12
    if valid:
        for i in range(3):
            var actual := bytes.decode_float(i * 4)
            print("SHADER_CONSTANT ", i, " = ", actual)
            valid = valid and abs(actual - expected[i]) < 0.00001
    for resource in [pipeline, uniforms, buffer, shader]:
        device.free_rid(resource)
    device.free()
    if not valid:
        push_error("Vulkan shader compiler changed fractional constants")
        quit(1)
        return
    print("ROADWARS_SHADER_CONSTANTS_OK")
    quit(0)
