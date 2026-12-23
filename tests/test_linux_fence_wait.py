"""Sleeping through the title's waits for the command processor. Work: djultra64.

Private: set FNR3_TEST_SDK to a prepared and built Linux SDK and FNR3_TEST_BUILD
to its CMake build tree, inside the same toolchain. The generated game code is
read from the project directory next to the SDK and never leaves the temporary
folder. Nothing here starts the game."""
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import tempfile
import unittest
from xenos_objects import XenosObjects

ROOT = Path(__file__).resolve().parents[1]
FUNCTIONS = ('__savegprlr_29', '__restgprlr_29', 'sub_8251B618', 'sub_82383350', 'sub_8237A7B0', 'sub_82379FA8',
             'sub_82379B00', 'sub_8237A3E0')
GUEST = '''#include "generated/default/fnr3_pch.h"
std::atomic<uint32_t> hang_reports{0};
#define STUB(name) extern "C" void name(PPCContext& __restrict, uint8_t*)
STUB(sub_8237A6B8) { std::abort(); }  // submits the open segment: every awaited fence is already sent
STUB(sub_82382FC8) {}                 // debug text
STUB(sub_82383218) { ++hang_reports; }
'''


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


@unittest.skipUnless(platform.system() == 'Linux', 'Linux wait contract')
class LinuxFenceWait(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sdk, cls.build = os.environ.get('FNR3_TEST_SDK'), os.environ.get('FNR3_TEST_BUILD')
        cls.compiler = shutil.which('clang++')
        if not cls.sdk or not cls.compiler:
            raise unittest.SkipTest('set FNR3_TEST_SDK and provide clang++')
        folder = tempfile.TemporaryDirectory(prefix='fnr3-fence-')
        cls.addClassCleanup(folder.cleanup)
        cls.home = Path(folder.name)
        cls.probe = None

    def run_program(self, *command):
        result = subprocess.run(command, capture_output=True, text=True, timeout=60,
                                env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('PASS', result.stdout)
        print(f'\n{result.stdout}{result.stderr}', end='')
        return result.stdout + result.stderr

    def hint(self, *flags):
        program = self.home / 'hint'
        # Production flags include NDEBUG. The contracts must still be able to fail.
        subprocess.run([self.compiler, '-std=c++23', '-O2', '-g', '-DNDEBUG', '-pthread', *flags,
                        '-I' + str(Path(self.sdk) / 'include'), str(ROOT / 'tests/linux_fence_hint_contract.cpp'),
                        '-o', str(program)], check=True)
        self.run_program(program, '40000')

    def test_hint(self): self.hint()
    def test_hint_with_thread_sanitizer(self): self.hint('-fsanitize=thread')
    def test_hint_with_address_sanitizer(self): self.hint('-fsanitize=address,undefined', '-fno-sanitize-recover=all')

    def title(self, mode):
        if not self.build:
            self.skipTest('set FNR3_TEST_BUILD')
        if not self.probe:
            project = Path(self.sdk).parent / 'project'
            (self.home / 'guest.cpp').write_text(GUEST + extract(project / 'generated/default'), encoding='utf-8')
            objects = XenosObjects(self.sdk, self.build, self.home)
            guest = objects.compile(self.home / 'guest.cpp', 'guest.o', flags=['-w', '-I' + str(project)])
            main = objects.compile(ROOT / 'tests/linux_fence_wait_contract.cpp', 'fence.o', flags=['-fno-access-control', '-w'])
            type(self).probe = objects.link('fence', main, flags=[str(guest), '-Wl,--export-dynamic-symbol=Fnr3GetFenceHint'])
        return self.run_program(self.probe, mode)

    def test_title_waits_with_the_option_off(self): self.assertNotIn('FNR3 fence wait', self.title('off'))
    def test_title_waits_without_hints_from_the_plugin(self): self.assertNotIn('FNR3 fence wait active', self.title('unconnected'))

    def test_title_waits_with_the_option_on(self):
        log = self.title('on')
        self.assertIn('FNR3 fence wait active', log)
        self.assertRegex(log, r'FNR3 fence wait: [1-9]\d* waits slept [1-9]\d* times')


if __name__ == '__main__':
    unittest.main()
