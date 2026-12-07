"""Reject platform/rendering ownership in the core and manual rendering backends."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FORBIDDEN = re.compile(r'godot|imgui|windows|win32|d3d|ddraw|dinput|dsound|qmdx|unistd|sys/|pthread|x11/|cocoa|mach/', re.I)
RENDER_TYPES = re.compile(
    r'\b(?:Renderer|PresentationResources|SceneState|UiImage|HudQuad|MeshHandle|MaterialHandle|'
    r'InstanceHandle|ParticleSystemHandle|MaterialSettings|ModelScope|ImDrawData|ImDrawList|ImGuiContext)\b')
RETIRED_PRESENTATION = re.compile(r'\b(?:NativeCanvas|CanvasDrawList|ServerRenderer|PresentationResources|ImDrawData|ImDrawList|MeshInstance2D)\b')
MANUAL_RENDER = re.compile(
    r'\b(?:canvas_item_add_\w+|mesh_create|material_create|shader_create|'
    r'instance_create\w*|particles_create|scenario_create|camera_create|free_rid|'
    r'compute_list_\w+|compute_pipeline_create)\s*\(')


def code_only(text):
    # Do not interpret documentation, resource paths or shader strings as C++ types.
    return re.sub(r'//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"', '', text)

def check(root=ROOT):
    errors = []
    for path in (root / 'game_src').rglob('*'):
        if path.suffix not in {'.cpp', '.hpp', '.h', '.cc'}:
            continue
        source = path.read_text(encoding='utf-8')
        for line, value in enumerate(source.splitlines(), 1):
            match = re.match(r'\s*#\s*include\s*[<"]([^>"]+)', value)
            if match:
                local = (root / match[1]).resolve()
                if local.is_file() and local.is_relative_to((root / 'game_src').resolve()):
                    continue
            if match and (FORBIDDEN.search(match[1]) or match[1].startswith('platform/')):
                errors.append(f'{path.relative_to(root)}:{line}: platform dependency {match[1]}')
        for line, value in enumerate(code_only(source).splitlines(), 1):
            if match := RENDER_TYPES.search(value):
                errors.append(f'{path.relative_to(root)}:{line}: rendering owner {match[0]}')
    for path in (root / 'platform').rglob('*'):
        if ('third_party' in path.parts or '.godot' in path.parts or
                path.suffix not in {'.cpp', '.hpp', '.gd'}):
            continue
        # This isolated numerical shader fixture never participates in presentation.
        if path.name == 'shader_constants_smoke_test.gd':
            continue
        source = path.read_text(encoding='utf-8')
        # User-authorized ImGui diagnostics are a platform-only exception. The world and
        # game UI retain native scene submission; retired renderers remain forbidden here too.
        relative = path.relative_to(root).as_posix()
        imgui_ui = relative in {
            'platform/godot/debug/imgui_overlay.hpp',
            'platform/godot/debug/imgui_overlay.cpp',
            'platform/godot/extension/debug_overlay.hpp',
            'platform/godot/extension/debug_overlay.cpp',
        }
        for line,value in enumerate(code_only(source).splitlines(),1):
            if match := RETIRED_PRESENTATION.search(value):
                if imgui_ui and match[0] in {'ImDrawData', 'ImDrawList'}:
                    continue
                errors.append(f'{path.relative_to(root)}:{line}: retired presentation {match[0]}')
        for line, value in enumerate(source.splitlines(), 1):
            if match := MANUAL_RENDER.search(value.split('//', 1)[0].split('#', 1)[0]):
                if (relative == 'platform/godot/extension/debug_overlay.cpp' and
                        match[0].split('(')[0].strip() in {
                            'canvas_item_add_set_transform', 'canvas_item_add_triangle_array'}):
                    continue
                errors.append(f'{path.relative_to(root)}:{line}: manual rendering {match[0]}')
    return errors

if __name__ == '__main__':
    errors = check()
    print('\n'.join(errors) if errors else 'Portable core boundary check passed')
    sys.exit(bool(errors))
