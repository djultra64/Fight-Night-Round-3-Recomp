"""Bands, targets, viewport, scissor and resolves of every preset. Work by djultra64.

Private: set FNR3_TEST_SDK to a prepared and built Linux SDK. The generated game
code is read from the project directory next to it, transformed as in the build
and never leaves the temporary folder. Nothing here starts the game."""
import importlib.util
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('native60', ROOT / 'tools/port-build/native60_transform.py')
native60 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(native60)
FUNCTIONS = ('822C21A8', '826DD288', '8223F520', '8223FC40', '8223FB60', '8223F9F8', '825FEAE8', '825FEB58',
             '825FEBD0', '825FE8E8', '8236E078', '8236E110', '8236E220', '8236F348', '8223F870', '8236FBF8',
             '8223FED8', '82240140', '8237D350', '8237D228', '823729C8', '82372900', '823703F8', '8237C480',
             '8224B900', '823701F0')
SAVES = re.compile(r'__(?:save|rest)gprlr_\d+')
# Return addresses that identify the eight planes in sub_8223FC40.
PLANES = ('822495D4', '82249668', '826DD574', '826DD5B4')


def extract(generated):
    text = '\n'.join(path.read_text(encoding='utf-8') for path in sorted(generated.glob('fnr3_recomp.*.cpp')))

    def function(name):
        found = re.findall(rf'^DEFINE_REX_FUNC\({name}\) \{{.*?^\}}$', text, re.M | re.S)
        if len(found) != 1:
            raise ValueError(f'{len(found)} definitions of {name}')
        return found[0]

    bodies = {address: function('sub_' + address) for address in FUNCTIONS}
    for address in native60.NATIVE_CANVAS:
        bodies[address] = native60.patch_function(address, bodies[address])
    helpers = sorted(set(SAVES.findall('\n'.join(bodies.values()))))
    calls = {address: text.count(f'\tctx.lr = 0x{address};\n\tsub_8223FC40(ctx, base);') for address in PLANES}
    return '\n'.join([*map(function, helpers), *bodies.values()]), calls


@unittest.skipUnless(sys.platform == 'linux', 'uses the Linux SDK build')
class NativeCanvasLayout(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sdk = Path(os.environ.get('FNR3_TEST_SDK', '/nonexistent')).absolute()
        project, compiler = sdk.parent / 'project', shutil.which('clang++')
        library = sdk / 'out/linux-amd64/librexruntime.so'
        if not compiler or not library.is_file() or not (project / 'generated/default/fnr3_pch.h').is_file():
            raise unittest.SkipTest('set FNR3_TEST_SDK to a built Linux SDK and supply clang++')
        directory = tempfile.TemporaryDirectory(prefix='fnr3-canvas-layout-')
        cls.addClassCleanup(directory.cleanup)
        home = Path(directory.name)
        code, cls.calls = extract(project / 'generated/default')
        (home / 'guest_functions.inc').write_text(code, encoding='utf-8')
        third = sdk / 'thirdparty'
        includes = [home, ROOT / 'src', project, sdk / 'include', third / 'fmt/include',
                    third / 'spdlog/include', third / 'simde', third / 'tomlplusplus/include']
        cls.probe = home / 'probe'
        built = subprocess.run(
            [compiler, '-std=gnu++23', '-O1', '-DNDEBUG', '-march=x86-64-v2', '-Wno-everything', '-pthread',
             '-DSPDLOG_COMPILED_LIB', '-DSPDLOG_FMT_EXTERNAL', *(f'-I{path}' for path in includes),
             str(ROOT / 'tests/native_canvas_layout_contract.cpp'), str(ROOT / 'src/port_resolution.cpp'),
             str(library), str(library.with_name('libspdlog.a')), str(library.with_name('libfmt.a')),
             f'-Wl,-rpath,{library.parent}', '-o', str(cls.probe)], capture_output=True, text=True, timeout=600)
        if built.returncode:
            raise RuntimeError(built.stderr[:6000])

    def run_probe(self, preset, layout):
        done = subprocess.run([self.probe, preset, layout], capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        print('\n' + done.stdout.strip())

    def test_planes_are_recognised_by_unique_callers(self):
        self.assertEqual(self.calls, dict.fromkeys(PLANES, 1))
        source = (ROOT / 'src/port_resolution.cpp').read_text()
        for address in PLANES:
            self.assertIn(f'lr==0x{address}', source)

    def test_720p_single_band(self): self.run_probe('720p', 'single')
    def test_1080p_single_band(self): self.run_probe('1080p', 'single')
    def test_1440p_single_band(self): self.run_probe('1440p', 'single')
    def test_2160p_single_band(self): self.run_probe('2160p', 'single')
    # Opting out must reproduce the original layout, not an approximation.
    def test_720p_console_bands(self): self.run_probe('720p', 'console')
    def test_1080p_console_bands(self): self.run_probe('1080p', 'console')


if __name__ == '__main__':
    unittest.main()
