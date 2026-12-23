"""Native canvas policy, settings migration and precompiled resolve shaders.

Project work: djultra64. The C++ contracts need any C++23 compiler. The shader
check reads the bytecode headers of the SDK named by FNR3_TEST_SDK."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


def compiler():
    return shutil.which('clang++') or shutil.which('g++')


def spirv_words(text):
    body = text[text.index('{') + 1:text.rindex('}')]
    return [int(word, 0) for word in re.findall(r'0x[0-9A-Fa-f]+|\b\d+\b', body)]


def constants(words):
    found, at = [], 5
    while at < len(words):
        length = words[at] >> 16
        if words[at] & 0xFFFF == 43 and length == 4:
            found.append(words[at + 3])
        at += length
    return found


class NativeCanvasPolicy(unittest.TestCase):
    def contract(self, name):
        if not compiler():
            self.skipTest('C++ compiler required')
        with tempfile.TemporaryDirectory(prefix='fnr3-canvas-policy-') as folder:
            program = Path(folder) / name
            subprocess.run([compiler(), '-std=c++23', '-O2', '-DNDEBUG', '-pthread', '-I' + str(ROOT / 'src'),
                            str(ROOT / 'tests' / (name + '.cpp')), '-o', str(program)],
                           check=True, capture_output=True, text=True, timeout=300)
            result = subprocess.run([program], capture_output=True, text=True, timeout=60)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            print('\n' + result.stdout.strip())

    @unittest.skipIf(os.name == 'nt', 'the Windows build compiles these with its own driver')
    def test_policy(self): self.contract('port_native_canvas_contract')

    @unittest.skipIf(os.name == 'nt', 'the Windows build compiles these with its own driver')
    def test_settings_migration(self): self.contract('port_settings_migration_contract')

    def test_resolve_shaders_have_one_edram_period(self):
        sdk = os.environ.get('FNR3_TEST_SDK')
        if not sdk:
            self.skipTest('set FNR3_TEST_SDK')
        headers = [path for path in Path(sdk).rglob('resolve_f*_cs.h')
                   if 'vulkan' in path.as_posix() and 'scaled' not in path.name]
        names = sorted(path.name for path in headers)
        self.assertEqual(len(names), 9, names)
        for path in headers:
            words = spirv_words(path.read_text())
            self.assertEqual(words[0], 0x07230203, path.name)
            # 2048 tiles of 80x16 samples: the only period to replace.
            self.assertEqual(constants(words).count(2048 * 80 * 16), 1, path.name)
        print(f'\n{len(names)} resolve shaders with a single 2048-tile period')


if __name__ == '__main__':
    unittest.main()
