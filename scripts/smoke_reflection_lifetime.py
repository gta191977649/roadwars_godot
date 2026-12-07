"""Render and retire native reflection atlases without loading the game extension."""
import argparse
import subprocess
from local_config import ROOT, runtime_executable

SCRIPT = """extends SceneTree
func _initialize():
    call_deferred("run")
func run():
    for cycle in 3:
        var viewport := SubViewport.new()
        viewport.size = Vector2i(128,128)
        viewport.own_world_3d = true
        viewport.render_target_update_mode = SubViewport.UPDATE_ALWAYS
        root.add_child(viewport)
        var world := Node3D.new()
        viewport.add_child(world)
        var camera := Camera3D.new()
        world.add_child(camera)
        camera.position = Vector3(0,1,5)
        camera.current = true
        var object := MeshInstance3D.new()
        object.mesh = BoxMesh.new()
        world.add_child(object)
        var probe := ReflectionProbe.new()
        probe.size = Vector3(10,10,10)
        probe.interior = true
        probe.update_mode = ReflectionProbe.UPDATE_ALWAYS
        world.add_child(probe)
        var light := OmniLight3D.new()
        light.position = Vector3(0,2,2)
        world.add_child(light)
        for frame in 8:
            await process_frame
            await RenderingServer.frame_post_draw
        viewport.queue_free()
        for frame in 4:
            await process_frame
            await RenderingServer.frame_post_draw
    print("REFLECTION_LIFETIME_OK")
    quit()
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--executable')
    args = parser.parse_args()
    stage = ROOT / 'build/reflection_lifetime'
    stage.mkdir(parents=True, exist_ok=True)
    (stage / 'project.godot').write_text('config_version=5\n[application]\nconfig/name="Reflection Lifetime"\n')
    (stage / 'test.gd').write_text(SCRIPT)
    (stage / '.godot').mkdir(exist_ok=True)
    (stage / '.godot/global_script_class_cache.cfg').write_text('list=[]\n')
    result = subprocess.run([str(args.executable or runtime_executable()), '--audio-driver', 'Dummy',
                             '--path', str(stage), '--script', 'res://test.gd'],
                            capture_output=True, text=True, timeout=90)
    output = result.stdout + result.stderr
    (stage / 'run.log').write_text(output, encoding='utf-8')
    print(output)
    return int(result.returncode != 0 or 'REFLECTION_LIFETIME_OK' not in output or
               'leaked' in output.lower() or 'ERROR:' in output)


if __name__ == '__main__':
    raise SystemExit(main())
