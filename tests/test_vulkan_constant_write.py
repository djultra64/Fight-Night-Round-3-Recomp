"""Compare normal and shortened shader-constant writes in the real SDK objects.

Work: djultra64. Linux, inside the toolchain that built the SDK. Set
FNR3_TEST_SDK to the prepared SDK and FNR3_TEST_BUILD to its CMake build tree.
"""
import os
from pathlib import Path
import platform
import subprocess
import tempfile
import unittest
from xenos_objects import XenosObjects

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / 'patches/rexglue-sdk-fnr3-vulkan-constant-write.patch'
SOURCE = 'src/graphics/vulkan/command_processor.cpp'
WRAP = '-Wl,--wrap=_ZN3rex8graphics12RegisterFile15GetRegisterInfoEj'


@unittest.skipUnless(platform.system() == 'Linux', 'links the Linux SDK objects')
class ConstantWrite(unittest.TestCase):
    def test_normal_and_fast_paths_are_identical(self):
        sdk, build = os.environ.get('FNR3_TEST_SDK'), os.environ.get('FNR3_TEST_BUILD')
        if not sdk or not build:
            self.skipTest('set FNR3_TEST_SDK and FNR3_TEST_BUILD')
        with tempfile.TemporaryDirectory(prefix='fnr3-constants-') as folder:
            sdk_objects = XenosObjects(sdk, build, folder)
            main = sdk_objects.compile(ROOT / 'tests/vulkan_constant_write_contract.cpp', 'contract.o',
                                       flags=['-fno-access-control', '-w'])
            normal = sdk_objects.compile(sdk_objects.without_patch(PATCH, SOURCE), 'normal.o', flags=['-w'])
            records = {}
            for mode, replaced in (('normal', {SOURCE: normal}), ('fast', {})):
                program = sdk_objects.link(mode, main, replaced, [WRAP])
                record = Path(folder) / (mode + '.bin')
                result = subprocess.run([program, mode, record], capture_output=True, text=True, timeout=300)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                print('\n'.join(line for line in result.stdout.splitlines() if mode in line))
                records[mode] = record.read_bytes()
            self.assertGreater(len(records['normal']), 1 << 20)
            self.assertTrue(records['normal'] == records['fast'], 'register or dirty state differs')
            print('identical records:', len(records['fast']), 'bytes')


if __name__ == '__main__':
    unittest.main()
