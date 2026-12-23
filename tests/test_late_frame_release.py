"""The late frame policy against the title's own swap protocol. Work by djultra64.

Private: set FNR3_TEST_SDK to a prepared and built Linux SDK. The generated game
code is read from the project directory next to it and never leaves the temporary
folder. Nothing here starts the game."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
FUNCTIONS = ('__savegprlr_27', '__savegprlr_29', '__restgprlr_27', '__restgprlr_29',
             'sub_8237A898', 'sub_82387E08', 'sub_82387ED8', 'sub_8237A9B8')


def extract(generated):
    found = {}
    for path in generated.glob('fnr3_recomp.*.cpp'):
        text = path.read_text(encoding='utf-8')
        for name in FUNCTIONS:
            match = re.search(rf'^DEFINE_REX_FUNC\({name}\) \{{.*?^\}}$', text, re.M | re.S)
            if match:
                if name in found:
                    raise ValueError('duplicate guest function ' + name)
                found[name] = match[0]
    return '\n'.join(found[name] for name in FUNCTIONS)


@unittest.skipUnless(sys.platform == 'linux', 'uses the Linux SDK build')
class LateFrameRelease(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sdk = Path(os.environ.get('FNR3_TEST_SDK', '/nonexistent')).absolute()
        project, compiler = sdk.parent / 'project', shutil.which('clang++')
        library = sdk / 'out/linux-amd64/librexruntime.so'
        if not compiler or not library.is_file() or not (project / 'generated/default/fnr3_pch.h').is_file():
            raise unittest.SkipTest('set FNR3_TEST_SDK to a built Linux SDK and supply clang++')
        directory = tempfile.TemporaryDirectory(prefix='fnr3-late-frame-')
        cls.addClassCleanup(directory.cleanup)
        home = Path(directory.name)
        (home / 'guest_functions.inc').write_text(extract(project / 'generated/default'), encoding='utf-8')
        third = sdk / 'thirdparty'
        includes = [home, ROOT / 'src', project, sdk / 'include', third / 'fmt/include',
                    third / 'spdlog/include', third / 'simde', third / 'tomlplusplus/include']
        cls.probe = home / 'probe'
        built = subprocess.run(
            [compiler, '-std=gnu++23', '-O2', '-DNDEBUG', '-march=x86-64-v2', '-Wno-everything', '-pthread',
             '-DSPDLOG_COMPILED_LIB', '-DSPDLOG_FMT_EXTERNAL', *(f'-I{path}' for path in includes),
             str(ROOT / 'tests/late_frame_release_contract.cpp'), str(ROOT / 'src/port_timing.cpp'),
             str(library), str(library.with_name('libspdlog.a')), str(library.with_name('libfmt.a')),
             f'-Wl,-rpath,{library.parent}', '-o', str(cls.probe)], capture_output=True, text=True, timeout=600)
        if built.returncode:
            raise RuntimeError(built.stderr[-6000:])

    def run_probe(self, mode):
        done = subprocess.run([self.probe, mode], capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        print(f'\n[{mode}]\n{done.stdout}', end='')

    def test_disabled_reproduces_the_original_schedule(self): self.run_probe('off')
    def test_enabled_releases_late_gameplay_frames(self): self.run_probe('on')


if __name__ == '__main__':
    unittest.main()
