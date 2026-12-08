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
            'engine_patch_sha256': package.patch_digest(),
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
        for changed in ['profile', 'binary', 'commit', 'patch']:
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
                    values['engine_patch_sha256' if changed == 'patch' else 'engine_commit'] = 'stale'
                    metadata.write_text(json.dumps(values))
                with patch.object(package, 'ROOT', root), patch.object(sys, 'platform', 'win32'):
                    with self.assertRaisesRegex(ValueError, 'stale or modified'):
                        package.default_templates()

    def test_absent_size_template_uses_existing_fallback(self):
        with tempfile.TemporaryDirectory() as temporary:
            with patch.object(package, 'ROOT', Path(temporary)), patch.object(sys, 'platform', 'win32'):
                self.assertIsNone(package.size_templates())


class PackageCacheTests(unittest.TestCase):
    def test_export_residue_is_archived_without_hiding_incomplete_packages(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            directory = root / 'bin/Debug'
            directory.mkdir(parents=True)
            executable, library = 'RoadWars-RE.exe', 'roadwars_godot.dll'
            (directory / executable).write_bytes(b'host')
            (directory / library).write_bytes(b'extension')
            residue = {library + '~RF1df4b45a.TMP': b'previous extension',
                       'RoadWars-RE.tmp': b'interrupted host'}
            for name, content in residue.items():
                (directory / name).write_bytes(content)
            self.assertIsNone(package.package_outputs(directory, executable, library))
            with patch.object(package, 'ROOT', root):
                package.archive_export_residue(directory, executable, library)
            self.assertEqual(set(package.package_outputs(directory, executable, library)),
                             {executable, library})
            archive, = (root / 'build/package-residue').iterdir()
            self.assertEqual({p.name: p.read_bytes() for p in archive.iterdir()}, residue)
            # User files are not silently removed, and missing outputs remain failures.
            (directory / 'notes.TMP').write_bytes(b'user data')
            with patch.object(package, 'ROOT', root):
                package.archive_export_residue(directory, executable, library)
            self.assertTrue((directory / 'notes.TMP').is_file())
            self.assertIsNone(package.package_outputs(directory, executable, library))
            (directory / 'notes.TMP').unlink()
            (directory / library).unlink()
            self.assertIsNone(package.package_outputs(directory, executable, library))

    def test_incremental_stage_prunes_removed_resources_and_keeps_import_cache(self):
        with tempfile.TemporaryDirectory() as temporary:
            stage = Path(temporary).resolve()
            files = {'current.gd': b'first', 'removed.gd': b'old'}
            def sync():
                package.sync_stage(stage, files, {k: package.digest(v) for k, v in files.items()})
            sync()
            stamp = (stage / 'current.gd').stat().st_mtime_ns
            (stage / '.godot').mkdir()
            imported = stage / '.godot/imported_texture'
            imported.write_bytes(b'cached')
            for name in files:
                (stage / (name + '.uid')).touch()
            del files['removed.gd']
            sync()
            self.assertFalse((stage / 'removed.gd').exists())
            self.assertFalse((stage / 'removed.gd.uid').exists())
            self.assertTrue((stage / 'current.gd.uid').exists())
            self.assertEqual((stage / 'current.gd').stat().st_mtime_ns, stamp)
            files['current.gd'] = b'other'
            sync()
            self.assertEqual((stage / 'current.gd').read_bytes(), b'other')
            self.assertEqual(imported.read_bytes(), b'cached')
