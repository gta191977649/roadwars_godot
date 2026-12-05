"""Only matching, intact size templates may become the default export host."""
import hashlib
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

SCRIPTS = Path(__file__).resolve().parents[2] / 'scripts'
sys.path.insert(0, str(SCRIPTS))
spec = importlib.util.spec_from_file_location('roadwars_package', SCRIPTS / 'package.py')
package = importlib.util.module_from_spec(spec)
spec.loader.exec_module(package)


class TemplateSelectionTests(unittest.TestCase):
    def fixture(self, root):
        directory = root / 'build/tools/export_templates-size' / (package.VERSION + '.stable')
        directory.mkdir(parents=True)
        profile = root / 'platform/godot/template_size.py'
        profile.parent.mkdir(parents=True)
        profile.write_bytes(b'profile')
        binary = directory / 'windows_release_x86_64.exe'
        binary.write_bytes(b'compiled template')
        metadata = {
            'engine_commit': package.DEPENDENCIES['godot_engine_commit'],
            'profile_sha256': hashlib.sha256(profile.read_bytes()).hexdigest(),
            'template_sha256': hashlib.sha256(binary.read_bytes()).hexdigest(),
        }
        (directory / 'roadwars_template.json').write_text(json.dumps(metadata))
        return directory, profile, binary

    def test_valid_size_template_is_preferred(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            directory, _, _ = self.fixture(root)
            with patch.object(package, 'ROOT', root), patch.object(sys, 'platform', 'win32'):
                self.assertEqual(package.default_templates(), directory)

    def test_changed_profile_or_binary_is_rejected(self):
        for changed in ['profile', 'binary', 'commit']:
            with self.subTest(changed=changed), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                directory, profile, binary = self.fixture(root)
                if changed == 'profile':
                    profile.write_bytes(b'changed')
                elif changed == 'binary':
                    binary.write_bytes(b'changed')
                else:
                    metadata = directory / 'roadwars_template.json'
                    values = json.loads(metadata.read_text())
                    values['engine_commit'] = 'wrong commit'
                    metadata.write_text(json.dumps(values))
                with patch.object(package, 'ROOT', root), patch.object(sys, 'platform', 'win32'):
                    with self.assertRaisesRegex(ValueError, 'stale or modified'):
                        package.default_templates()

    def test_absent_size_template_uses_existing_fallback(self):
        with tempfile.TemporaryDirectory() as temporary:
            with patch.object(package, 'ROOT', Path(temporary)), patch.object(sys, 'platform', 'win32'):
                self.assertIsNone(package.size_templates())
