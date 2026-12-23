"""Every guest image reaches the host with a saturated GPU. Work by djultra64.

Private: set FNR3_TEST_SDK to a prepared and built Linux SDK. Nothing here starts
the game, opens a window or uses a GPU."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(sys.platform == 'linux', 'uses the Linux SDK build')
class GuestQueue(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sdk = Path(os.environ.get('FNR3_TEST_SDK', '/nonexistent')).absolute()
        if not shutil.which('clang++') or not (cls.sdk / 'out/linux-amd64/librexruntime.so').is_file():
            raise unittest.SkipTest('set FNR3_TEST_SDK to a built Linux SDK and supply clang++')

    def build(self, name, directory):
        library, third = self.sdk / 'out/linux-amd64/librexruntime.so', self.sdk / 'thirdparty'
        includes = [ROOT / 'src', self.sdk / 'include', third / 'fmt/include', third / 'spdlog/include', third / 'simde',
                    third / 'tomlplusplus/include', third / 'imgui', third / 'sdl3/include']
        probe = Path(directory, name)
        built = subprocess.run(
            ['clang++', '-std=gnu++23', '-O2', '-DNDEBUG', '-march=x86-64-v2', '-Wno-everything', '-pthread',
             '-DSPDLOG_COMPILED_LIB', '-DSPDLOG_FMT_EXTERNAL', *(f'-I{path}' for path in includes),
             str(ROOT / 'tests' / f'{name}.cpp'), str(library), str(library.with_name('libspdlog.a')),
             str(library.with_name('libfmt.a')), f'-Wl,-rpath,{library.parent}', '-o', str(probe)],
            capture_output=True, text=True, timeout=600)
        self.assertEqual(built.returncode, 0, built.stderr[-6000:])
        return probe

    def test_no_image_is_skipped_behind_two_frames(self):
        with tempfile.TemporaryDirectory(prefix='fnr3-guest-queue-') as directory:
            probe = self.build('guest_queue_contract', directory)
            done = subprocess.run([probe], capture_output=True, text=True, timeout=300)
            self.assertEqual((done.returncode, done.stdout), (0, 'ok\n'), done.stderr)
            # The SDK rule keeps losing one image in two under the same scenes.
            self.assertEqual(subprocess.run([probe, '--depth=3'], capture_output=True, timeout=300).returncode, 1)


if __name__ == '__main__':
    unittest.main()
