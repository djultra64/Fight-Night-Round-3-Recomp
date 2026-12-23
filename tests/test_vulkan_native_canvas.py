"""Clear, resolve and sample a whole guest canvas with the real Vulkan plugin.

Work: djultra64. Linux, inside the toolchain that built the SDK, on the software
driver: neither the game nor the GPU of the machine take part. Set FNR3_TEST_SDK
to the prepared SDK and FNR3_TEST_BUILD to its CMake build tree.
"""
import os
from pathlib import Path
import platform
import subprocess
import tempfile
import unittest
from xenos_objects import XenosObjects

ROOT = Path(__file__).resolve().parents[1]
DRIVERS = [Path(folder) / 'lvp_icd.x86_64.json' for folder in
           ('/usr/lib/x86_64-linux-gnu/GL/default/lib/vulkan/icd.d', '/usr/share/vulkan/icd.d')]


@unittest.skipUnless(platform.system() == 'Linux', 'links the Linux SDK objects')
class NativeCanvas(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sdk, build = os.environ.get('FNR3_TEST_SDK'), os.environ.get('FNR3_TEST_BUILD')
        if not sdk or not build:
            raise unittest.SkipTest('set FNR3_TEST_SDK and FNR3_TEST_BUILD')
        cls.driver = next((path for path in DRIVERS if path.is_file()), None)
        if not cls.driver:
            raise unittest.SkipTest('no software Vulkan driver')
        folder = tempfile.TemporaryDirectory(prefix='fnr3-canvas-')
        cls.addClassCleanup(folder.cleanup)
        objects = XenosObjects(sdk, build, folder.name)
        main = objects.compile(ROOT / 'tests/vulkan_native_canvas_contract.cpp', 'contract.o',
                               flags=['-fno-access-control', '-w'])
        cls.program = objects.link('contract', main, flags=['-rdynamic'])

    def contract(self, width, height, layout, bands):
        environment = {**os.environ, 'VK_ICD_FILENAMES': str(self.driver), 'VK_DRIVER_FILES': str(self.driver),
                       'LP_NUM_THREADS': '4'}
        result = subprocess.run([self.program, str(width), str(height), layout], capture_output=True,
                                text=True, timeout=600, env=environment)
        self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
        report = next(line for line in result.stdout.splitlines() if line.startswith(f'{width}x{height} '))
        print(report)
        self.assertIn(f': {bands} band(s), ', report)
        self.assertNotIn('[error]', result.stdout + result.stderr)

    def test_original_720p_bands(self): self.contract(1280, 720, 'console', 3)
    def test_original_1080p_bands(self): self.contract(1920, 1080, 'console', 5)
    def test_720p(self): self.contract(1280, 720, 'single', 1)
    def test_1080p(self): self.contract(1920, 1080, 'single', 1)
    def test_1440p(self): self.contract(2560, 1440, 'single', 1)
    def test_2160p(self): self.contract(3840, 2160, 'single', 1)


if __name__ == '__main__':
    unittest.main()
