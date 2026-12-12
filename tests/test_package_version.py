"""The launcher package, executable and CMake release line must agree. djultra64."""
import ast
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]


class PackageVersion(unittest.TestCase):
    def test_release_identity(self):
        tree = ast.parse((ROOT / 'tools/port_build.py').read_text(encoding='utf-8'))
        (version,) = [ast.literal_eval(n.value) for n in tree.body
                      if isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and
                          t.id == 'VERSION' for t in n.targets)]
        self.assertRegex(version, r'^\d+\.\d+\.\d+(?:-rc[1-9]\d*)?$')
        core = version.split('-')[0]
        self.assertIn('project(fnr3 VERSION ' + core + ' ', (ROOT / 'CMakeLists.txt').read_text())
        app = (ROOT / 'src/fnr3_app.h').read_text(encoding='utf-8')
        self.assertIn('Fight Night Round 3 Recomp v' + version + '"', app)
        self.assertIn('build ' + version + ', work djultra64', app)
        self.assertTrue((ROOT / 'docs/beta' / f'release-notes-{version}.md').is_file())
        latest = re.search(r'^## ([^ \n]+)', (ROOT / 'CHANGELOG.md').read_text(encoding='utf-8'), re.M)
        self.assertEqual(version, latest.group(1))
