"""Both distribution formats must ship Easy Setup beside the game. Work: djultra64."""
import importlib.util
import json
from pathlib import Path
import tarfile
import tempfile
import unittest
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).resolve().parents[1]


def load_tool(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / 'tools' / (name + '.py'))
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    return tool


class LauncherPackages(unittest.TestCase):
    def test_both_archives_carry_launcher_and_manifest(self):
        build = load_tool('port_build')
        release = load_tool('release_archive')
        for target, start, artifacts in (
                ('win-amd64', 'launch.cmd', ['fnr3.exe', 'fnr3-launcher.exe', 'rexruntime.dll', 'rexgpu-xenos.dll']),
                ('linux-amd64', 'launch.sh', ['fnr3', 'fnr3-launcher', 'librexruntime.so', 'librexgpu-xenos.so'])):
            with self.subTest(target=target), tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                home, sdk, project, work = build.layout(target, root)
                home.mkdir(parents=True)
                (home / 'sdk-inputs.json').write_text('{}')
                stage = work / 'stage'
                stage.mkdir(parents=True)
                for name in artifacts:
                    (stage / name).write_bytes(b'native fixture')
                build.write_json(work / 'build-record.json', {
                    'owner': 'djultra64', 'target': target,
                    'sdk': {'sdk_commit': build.PIN, 'patch_application': 'explicit-directory-v1',
                            'patches': {p: build.sha(build.patch_file(p)) for p in build.PATCHES}},
                    'sdk_inputs_sha256': build.sha(home / 'sdk-inputs.json'),
                    'clock': 'native60-phase-preserved', 'configuration': 'Release',
                    'artifacts': build.files_manifest(stage)})
                package = root / 'game'
                with patch.object(build, 'layout', return_value=(home, sdk, project, work)), \
                        patch.object(build, 'bundle_installer'):
                    build.package_port(target, package)
                manifest = json.loads((package / 'package-manifest.json').read_text())
                record = json.loads((package / 'build-record.json').read_text())
                self.assertEqual(manifest['version'], build.VERSION)
                self.assertEqual(record['version'], build.RUNTIME_VERSION)
                files = manifest['files']
                self.assertFalse(any(Path(f).suffix.lower() in {'.py', '.pyc', '.pyw', '.pyd'} for f in files))
                self.assertFalse(any('python' in Path(f).name.lower() for f in files))
                self.assertIn(artifacts[1], (package / start).read_text())
                self.assertNotIn('python', (package / start).read_text().lower())
                self.assertNotIn('Requires Python', (package / 'README.txt').read_text())
                for name in ('recomplauncher.json', 'support/original-glyph-hashes.json', artifacts[1], start):
                    self.assertIn(name, files)
                    self.assertEqual(files[name], build.sha(package / name))
                profile = json.loads((package / 'recomplauncher.json').read_text(encoding='utf-8'))
                self.assertEqual(files['recomplauncher.json'], build.sha(ROOT / 'recomplauncher.json'))
                for phase in ('prepare', 'start'):
                    self.assertEqual([p for p in profile[phase]['program'] if (package / p).is_file()], [start])
                archive = root / ('game.zip' if start == 'launch.cmd' else 'game.tar.gz')
                release.archive_package(package, archive)
                if start == 'launch.cmd':
                    with zipfile.ZipFile(archive) as content:
                        names = content.namelist()
                else:
                    with tarfile.open(archive) as content:
                        names = content.getnames()
                for name in ('recomplauncher.json', 'support/original-glyph-hashes.json', start, *artifacts):
                    self.assertIn('game/' + name, names)
