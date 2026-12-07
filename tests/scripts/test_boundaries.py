import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('boundaries', ROOT / 'scripts/check_boundaries.py')
boundaries = importlib.util.module_from_spec(spec)
spec.loader.exec_module(boundaries)


class PresentationBoundaryTests(unittest.TestCase):
    def inspect(self, source, native=''):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'game_src').mkdir()
            (root / 'game_src/owner.cpp').write_text(source)
            target = root / 'platform/godot'
            target.mkdir(parents=True)
            (target / 'view.gd').write_text(native)
            return boundaries.check(root)

    def test_rendering_contract_cannot_reenter_core(self):
        self.assertTrue(self.inspect('class Renderer {};'))
        self.assertTrue(self.inspect('void show(HudQuad quad);'))
        self.assertTrue(self.inspect('#include "platform/godot/view.hpp"'))

    def test_triangle_batch_and_renderer_facades_are_rejected(self):
        for name in ('NativeCanvas','CanvasDrawList','ServerRenderer','PresentationResources',
                     'ImDrawData','ImDrawList','MeshInstance2D'):
            self.assertTrue(self.inspect('',f'class {name} {{}};'))
        self.assertTrue(self.inspect('class SceneState {};'))
        self.assertTrue(self.inspect('void ui(UiImage image);'))

    def test_native_scene_resources_are_allowed(self):
        self.assertFalse(self.inspect('struct Transform {}; // Renderer is host-only',
                                     'var mesh := MeshInstance3D.new()'))
        self.assertFalse(self.inspect('const char* label = "Renderer";'))

    def test_imgui_is_platform_only_with_a_narrow_canvas_exception(self):
        self.assertTrue(self.inspect('#include <imgui.h>'))
        self.assertTrue(self.inspect('struct ImGuiContext;'))
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'game_src').mkdir()
            path = root / 'platform/godot/extension/debug_overlay.cpp'
            path.parent.mkdir(parents=True)
            path.write_text('void render(ImDrawData* data) {\n'
                            'server->canvas_item_add_triangle_array(item);\n}')
            self.assertFalse(boundaries.check(root))
            path.write_text('server->mesh_create();\nclass ServerRenderer {};')
            self.assertEqual(len(boundaries.check(root)), 2)

    def test_manual_submission_and_compute_are_rejected(self):
        self.assertTrue(self.inspect('', 'RenderingServer.mesh_create()'))
        self.assertTrue(self.inspect('', 'device.compute_list_begin()'))
        self.assertTrue(self.inspect('', 'server->canvas_item_add_triangle_array(item);'))

    def test_debug_tools_do_not_escape_platform_submission_checks(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / 'game_src').mkdir()
            path = root / 'platform/debug/viewer.cpp'
            path.parent.mkdir(parents=True)
            path.write_text('server->mesh_create();')
            self.assertTrue(boundaries.check(root))


if __name__ == '__main__':
    unittest.main()
