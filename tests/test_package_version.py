"""Check the release identity and the build shipped in each package. djultra64."""
import ast
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]


class PackageVersion(unittest.TestCase):
    def test_release_identity(self):
        tree = ast.parse((ROOT / 'tools/port_build.py').read_text(encoding='utf-8'))
        versions = {t.id: ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign)
                    for t in n.targets if isinstance(t, ast.Name) and t.id in {'VERSION', 'RUNTIME_VERSION'}}
        version, runtime = versions['VERSION'], versions['RUNTIME_VERSION']
        self.assertRegex(version, r'^\d+\.\d+\.\d+(?:-rc[1-9]\d*)?$')
        # The 1.0.11 packages ship the identical 1.0.10 game on both platforms.
        if version != runtime:
            self.assertEqual((version, runtime), ('1.0.11', '1.0.10'))
        core = runtime.split('-')[0]
        self.assertIn('project(fnr3 VERSION ' + core + ' ', (ROOT / 'CMakeLists.txt').read_text())
        app = (ROOT / 'src/fnr3_app.h').read_text(encoding='utf-8')
        self.assertIn('Fight Night Round 3 Recomp v' + runtime + '"', app)
        self.assertIn('build ' + runtime + ', work djultra64', app)
        self.assertTrue((ROOT / 'docs/beta' / f'release-notes-{version}.md').is_file())
        latest = re.search(r'^## ([^ \n]+)', (ROOT / 'CHANGELOG.md').read_text(encoding='utf-8'), re.M)
        self.assertEqual(version, latest.group(1))
