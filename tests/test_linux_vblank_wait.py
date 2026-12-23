"""Linux vblank wait contracts: header, real vblank loop and real PM4 wait.

Work: djultra64. Set FNR3_TEST_SDK to the prepared SDK. The PM4 contract also
needs FNR3_TEST_BUILD, its CMake build tree, inside the same toolchain.
"""
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile
import unittest
from linux_vblank_emitter_fixture import generate
from xenos_objects import XenosObjects

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(platform.system() == 'Linux', 'Linux wait contract')
class LinuxVblankWait(unittest.TestCase):
    def setUp(self):
        self.sdk = os.environ.get('FNR3_TEST_SDK')
        self.compiler = shutil.which('clang++') or shutil.which('g++')
        if not self.sdk or not self.compiler:
            self.skipTest('set FNR3_TEST_SDK and provide a C++ compiler')
        folder = tempfile.TemporaryDirectory(prefix='fnr3-vblank-')
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)

    def run_program(self, program):
        result = subprocess.run([program], capture_output=True, text=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('PASS', result.stdout)

    def compile_and_run(self, source):
        program = self.home / 'contract'
        # Production flags include NDEBUG. The contracts must still be able to fail.
        subprocess.run([self.compiler, '-std=c++23', '-O2', '-DNDEBUG', '-pthread',
                        '-I' + str(Path(self.sdk) / 'src/graphics'), str(source), '-o', str(program)], check=True)
        self.run_program(program)

    def test_hint_and_bounded_sleep(self):
        self.compile_and_run(ROOT / 'tests/linux_vblank_contract.cpp')

    def test_real_vblank_loop_on_simulated_clock(self):
        source = self.home / 'emitter.cpp'
        source.write_text(generate(Path(self.sdk)), encoding='utf-8')
        self.compile_and_run(source)

    def test_real_wait_packet(self):
        build = os.environ.get('FNR3_TEST_BUILD')
        if not build:
            self.skipTest('set FNR3_TEST_BUILD')
        objects = XenosObjects(self.sdk, build, self.home)
        main = objects.compile(ROOT / 'tests/linux_vblank_wait_contract.cpp', 'wait.o', flags=['-fno-access-control', '-w'])
        self.run_program(objects.link('wait', main))


if __name__ == '__main__':
    unittest.main()
