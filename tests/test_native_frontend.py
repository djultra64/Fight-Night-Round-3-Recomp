"""The player launcher must build the same private frontend without Python."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import frontend_overrides as m


class NativeFrontendTests(unittest.TestCase):
    def test_codegen_needs_only_build_sources(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for name in ('tools/frontend_overrides.py', 'tools/native-launcher/frontend_codegen.py'):
                target = root / name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ROOT / name, target)
            output = root / 'build/frontend_generated.h'
            command = [sys.executable, '-B', root / 'tools/native-launcher/frontend_codegen.py', output]
            subprocess.run(command, cwd=root, check=True)
            header = output.read_bytes()
            self.assertIn(b'PortGraphicsEvent', header)
            self.assertIn(b'PortSaveEditedProfile', header)
            for digest in {**m.SOURCE_HASHES, **m.SIBLING_HASHES}.values():
                self.assertIn(digest.encode(), header)
            subprocess.run(command, cwd=root, env={**os.environ, 'PYTHONHASHSEED': '1'}, check=True)
            self.assertEqual(output.read_bytes(), header)

    @unittest.skipUnless(os.getenv('FNR3_NATIVE_PACKAGE'),
                         'requires a native launcher package and private USA data')
    def test_native_frontend_matches_python(self):
        game = Path(os.getenv('FNR3_TEST_GAME_DATA', ROOT / 'assets')).resolve()
        package = Path(os.environ['FNR3_NATIVE_PACKAGE']).resolve()
        launcher = package / (
            'fnr3-launcher.exe' if os.name == 'nt' else 'fnr3-launcher')
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            reference = root / 'reference'
            m.generate(ROOT, reference, game_data_root=game)
            subprocess.run([launcher, '--prepare-only', '--game-data-root', game,
                            '--user-data-root', root / 'user', '--cache-root', root / 'cache'],
                           check=True, cwd=package, timeout=300)
            output = root / 'user/port-overrides'
            self.assertEqual(json.loads((output / 'manifest.json').read_bytes()),
                             json.loads((reference / 'manifest.json').read_bytes()))
            for name in {**m.SOURCE_HASHES, **m.SIBLING_HASHES}:
                self.assertEqual(m.sha256((output / name).read_bytes()),
                                 m.sha256((reference / name).read_bytes()), name)


if __name__ == '__main__':
    unittest.main()
