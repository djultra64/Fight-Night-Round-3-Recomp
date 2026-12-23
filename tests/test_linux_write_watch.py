"""Watched guest pages without reading the process maps. Work: djultra64.

Set FNR3_TEST_SDK to a prepared and built Linux SDK. Uses its real fault handler
and heaps. The sanitizers cover the two changed sources, built into the test."""
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CHANGED = ('src/system/mmio_handler.cpp', 'src/system/xmemory.cpp')


@unittest.skipUnless(platform.system() == 'Linux', 'Linux fault handler')
class LinuxWriteWatch(unittest.TestCase):
    def setUp(self):
        self.sdk = Path(os.environ.get('FNR3_TEST_SDK', '/nonexistent')).absolute()
        self.compiler = shutil.which('clang++')
        self.library = self.sdk / 'out/linux-amd64/librexruntime.so'
        if not self.compiler or not self.library.is_file():
            self.skipTest('set FNR3_TEST_SDK to a built Linux SDK and supply clang++')
        folder = tempfile.TemporaryDirectory(prefix='fnr3-watch-')
        self.addCleanup(folder.cleanup)
        self.home = Path(folder.name)

    def run_contract(self, *arguments, flags=(), sources=()):
        third = self.sdk / 'thirdparty'
        includes = [self.sdk / 'include', self.sdk / 'src', third / 'fmt/include', third / 'spdlog/include',
                    third / 'simde', third / 'tomlplusplus/include']
        program = self.home / 'contract'
        subprocess.run([self.compiler, '-std=gnu++23', '-O2', '-g', '-DNDEBUG', '-march=x86-64-v2', '-w', '-pthread',
                        '-fno-access-control', '-DSPDLOG_COMPILED_LIB', '-DSPDLOG_FMT_EXTERNAL', *flags,
                        *(f'-I{path}' for path in includes), str(ROOT / 'tests/linux_write_watch_contract.cpp'),
                        *(str(self.sdk / source) for source in sources), str(self.library),
                        str(self.library.with_name('libspdlog.a')), str(self.library.with_name('libfmt.a')),
                        f'-Wl,-rpath,{self.library.parent}', '-o', str(program)], check=True, timeout=600)
        result = subprocess.run([program, *arguments], capture_output=True, text=True, timeout=300,
                                env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0:allow_user_segv_handler=1:handle_segv=0',
                                     'TSAN_OPTIONS': 'report_signal_unsafe=0:handle_segv=0:halt_on_error=1'})
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr[-6000:])
        self.assertIn('PASS', result.stdout)
        print(f'\n{result.stdout}', end='')

    def test_real_handler(self): self.run_contract('check')
    def test_cost_of_a_fault(self): self.run_contract('bench')
    def test_with_thread_sanitizer(self): self.run_contract('check', '4', flags=['-fsanitize=thread'], sources=CHANGED)
    def test_with_address_sanitizer(self):
        self.run_contract('check', '4', flags=['-fsanitize=address,undefined', '-fno-sanitize=alignment,vptr,function',
                                               '-fno-sanitize-recover=all'], sources=CHANGED)


if __name__ == '__main__':
    unittest.main()
