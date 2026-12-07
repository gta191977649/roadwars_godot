"""Exercise the custom template with isolated native rendering, audio and UI fixtures."""
import argparse
import json
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
from local_config import ROOT, load_config, game_directory
from stage_godot_validation import stage_project


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--template', type=Path, required=True)
    parser.add_argument('--label', choices=['baseline', 'size'], default='size')
    parser.add_argument('--case', action='append', dest='selected_cases', help='Run only the named fixture (repeatable)')
    args = parser.parse_args()
    engine = args.template.resolve()
    output = ROOT / 'build' / ('template-validation' if args.label == 'size' else 'template-baseline-validation')
    output.mkdir(parents=True, exist_ok=True)
    identity = hashlib.sha256(engine.read_bytes()).hexdigest()[:12]
    application_name = 'RoadWars ' + args.label.title() + ' Template ' + identity + ' Validation'
    project = stage_project(ROOT / 'platform/godot/project', output / 'project', application_name)
    shutil.copy2(ROOT / 'build/artifacts/godot-release/roadwars_godot.dll',
                 project / 'bin/roadwars_godot.dll')
    options = {'cwd': ROOT, 'capture_output': True, 'text': True, 'encoding': 'utf-8',
               'errors': 'replace', 'timeout': 240}
    if os.name == 'nt':
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
        options['startupinfo'] = startup
    # Release templates intentionally ignore --script overrides. Select the test
    # through an exported custom main loop, using only application user arguments.
    dispatcher = """class_name RoadWarsTemplateMainLoop
extends SceneTree
func _initialize() -> void:
    for argument in OS.get_cmdline_user_args():
        if argument.begins_with("--template-case="):
            var fixture = load("res://" + argument.trim_prefix("--template-case=") + ".gd")
            if fixture == null:
                quit(1)
                return
            call_deferred("set_script", fixture)
            call_deferred("_initialize")
            return
    push_error("Missing template fixture selector")
    quit(1)
"""
    (project / 'template_main_loop.gd').write_text(dispatcher)
    (project / 'template_empty.tscn').write_text('[gd_scene format=3]\n\n[node name="TemplateValidationRoot" type="Node"]\n')
    settings = project / 'project.godot'
    settings.write_text(settings.read_text().replace('run/main_scene="res://bootstrap.tscn"',
        'run/main_scene="res://template_empty.tscn"\nrun/main_loop_type="RoadWarsTemplateMainLoop"'))
    editor = load_config()['godot_executable']
    imported = subprocess.run([editor, '--headless', '--audio-driver', 'Dummy', '--path', str(project),
                               '--editor', '--import', '--quit'], **options)
    (output / 'import.log').write_text(imported.stdout + imported.stderr, encoding='utf-8')
    if imported.returncode or 'ERROR:' in imported.stderr:
        raise ValueError('Validation project import failed')
    # Official templates reject --path. Validate the real exported runtime with
    # the test scripts embedded, rather than enabling extra engine build features.
    presets = (ROOT / 'platform/godot/export_presets.cfg').read_text()
    presets = presets.replace('[preset.0.options]', '[preset.0.options]\ncustom_template/release="' +
                              str(engine).replace('\\', '/') + '"')
    (project / 'export_presets.cfg').write_text(presets)
    distribution = output / 'bin'
    distribution.mkdir(exist_ok=True)
    runtime = distribution / 'RoadWars-Validation.exe'
    exported = subprocess.run([editor, '--headless', '--audio-driver', 'Dummy', '--path', str(project),
                               '--export-release', 'Windows', str(runtime)], **options)
    export_text = exported.stdout + exported.stderr
    (output / 'export.log').write_text(export_text, encoding='utf-8')
    if exported.returncode or 'ERROR:' in export_text:
        raise ValueError('Validation export failed; see ' + str(output / 'export.log'))
    game = str(game_directory())
    common = ['--no-debug-overlay', '--game-dir=' + game, '--capture-dir=' + str(output)]
    driving = ['--race-track=Dark Forest', '--race-vehicle=Animal']
    cases = [
        ('lifecycle-headless', 'smoke_test', ['--headless'], ['--diagnostic'], 'ROADWARS_SMOKE_OK'),
        ('render-vulkan', 'smoke_test', ['--rendering-driver', 'vulkan'], ['--diagnostic'], 'ROADWARS_SMOKE_OK'),
        ('render-opengl', 'smoke_test', ['--rendering-method', 'gl_compatibility', '--rendering-driver', 'opengl3'], ['--diagnostic'], 'ROADWARS_SMOKE_OK'),
        ('native-scene-vulkan', 'graphics_backend_probe', [], ['--graphics-probe-output=' + str(output / 'vulkan-probe.txt')], 'ROADWARS_NATIVE_SCENE_PROBE_OK'),
        ('shader-constants', 'shader_constants_smoke_test', [], [], 'ROADWARS_SHADER_CONSTANTS_OK'),
        ('fog', 'fog_smoke_test', [], ['--diagnostic'], 'ROADWARS_FOG_SMOKE_OK'),
        ('frontend', 'menu_smoke_test', [], [], 'ROADWARS_MENU_SMOKE_OK'),
        ('style', 'frontend_style_smoke_test', [], [], 'ROADWARS_FRONTEND_STYLE_SMOKE_OK'),
        ('race-menu', 'race_menu_smoke_test', [], [], 'ROADWARS_RACE_MENU_SMOKE_OK'),
        ('season', 'season_menu_smoke_test', [], [], 'ROADWARS_SEASON_MENU_SMOKE_OK'),
        ('graphics-menu', 'graphics_menu_smoke_test', [], [], 'ROADWARS_GRAPHICS_MENU_OK'),
        ('backend-switch-vulkan', 'graphics_backends_smoke_test', [], [], 'ROADWARS_GRAPHICS_BACKENDS_OK'),
        ('backend-switch-opengl', 'graphics_backends_smoke_test', ['--rendering-method', 'gl_compatibility', '--rendering-driver', 'opengl3'], [], 'ROADWARS_GRAPHICS_BACKENDS_OK'),
        ('sound-options', 'sound_options_smoke_test', [], [], 'ROADWARS_SOUND_OPTIONS_SMOKE_OK'),
        ('spatial-audio', 'spatial_audio_smoke_test', [], driving, 'ROADWARS_SPATIAL_AUDIO_SMOKE_OK'),
        ('original-race', 'race_smoke_test', [], driving, 'ROADWARS_RACE_SMOKE_OK'),
        ('chrome', 'chrome_assets_smoke_test', [], [], 'ROADWARS_CHROME_ASSETS_OK'),
        ('engine-audio', 'audio_smoke_test', [], driving, 'ROADWARS_AUDIO_SMOKE_OK'),
        ('music', 'music_smoke_test', [], driving, 'ROADWARS_MUSIC_SMOKE_OK'),
        ('startup-dialog', 'startup_smoke_test', [], ['--game-dir=missing-assets', '--test-wait',
             '--test-root=' + game, '--test-fixture=' + game], 'ROADWARS_STARTUP_SMOKE_OK'),
        ('debug-overlay', 'debug_overlay_smoke_test', [], ['--diagnostic'], 'ROADWARS_DEBUG_OVERLAY_SMOKE_OK'),
    ]
    results = []
    for name, script, engine_args, user_args, marker in cases:
        if args.selected_cases and name not in args.selected_cases:
            continue
        # Reset preferences only in this dedicated validation namespace so one
        # graphics-menu fixture cannot change a later fixture's startup defaults.
        if os.name == 'nt':
            user = Path(os.environ['APPDATA']) / 'Godot/app_userdata' / application_name
            for preference in ['graphics.cfg', 'graphics.cfg.tmp', 'graphics.last-good.cfg', 'sound.cfg', 'sound.cfg.tmp']:
                (user / preference).unlink(missing_ok=True)
        log = output / (name + '.log')
        case_common = [arg for arg in common if name != 'debug-overlay' or arg != '--no-debug-overlay']
        command = [str(runtime), '--audio-driver', 'Dummy', '--log-file', str(log),
                   *engine_args, '--', '--template-case=' + script, '--capture=' + str(output / (name + '.png')), *case_common, *user_args]
        result = subprocess.run(command, **options)
        text = result.stdout + result.stderr
        if log.is_file():
            text += log.read_text(encoding='utf-8', errors='replace')
        (output / (name + '.combined.log')).write_text(text, encoding='utf-8')
        valid = result.returncode == 0 and marker in text and 'leaked' not in text.lower()
        valid = valid and 'SCRIPT ERROR:' not in text
        if name != 'debug-overlay':
            valid = valid and 'ERROR:' not in text
        results.append({'case': name, 'passed': valid, 'exit_code': result.returncode})
        (output / 'results.json').write_text(json.dumps(results, indent=2) + '\n')
        print(('PASS ' if valid else 'FAIL ') + name, flush=True)
        if not valid:
            print('See ' + str(output / (name + '.combined.log')), flush=True)
    if not results:
        raise ValueError('No matching template fixtures selected')
    if any(not result['passed'] for result in results):
        return 1
    print('ROADWARS_TEMPLATE_SMOKE_OK', flush=True)
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
