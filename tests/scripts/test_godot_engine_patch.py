"""The engine patch is repeatable and refuses unrelated source changes."""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'scripts'))
import godot_engine_patch as engine


class EnginePatchTests(unittest.TestCase):
    def test_idempotent_and_preserves_unknown_changes(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            target = root / engine.RELATIVE_PATH
            target.parent.mkdir(parents=True)
            original = engine.ANCHOR + "}\n"
            target.write_text(original)
            def git(command, **kwargs):
                return original.encode() if command[1] == 'show' else ''
            with patch.object(engine.subprocess, 'check_output', side_effect=git):
                engine.apply_patch(root)
                expected = target.read_text()
                self.assertIn('free_rid(p_reflection_atlas->color_buffer)', expected)
                engine.apply_patch(root)
                self.assertEqual(target.read_text(), expected)
                target.write_text(expected + '// local modification\n')
                with self.assertRaisesRegex(ValueError, 'Preserving unexpected'):
                    engine.apply_patch(root)
                self.assertTrue(target.read_text().endswith('// local modification\n'))

    def test_unrelated_engine_file_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            def git(command, **kwargs):
                return engine.ANCHOR.encode() if command[1] == 'show' else 'unrelated.cpp\n'
            with patch.object(engine.subprocess, 'check_output', side_effect=git):
                with self.assertRaisesRegex(ValueError, 'outside the approved'):
                    engine.apply_patch(Path(directory))
