"""The options that ship on, how to turn them off, and no diagnostic probes. Work: djultra64.

The first class reads the sources and runs everywhere. For the second set
FNR3_TEST_SDK to a prepared and built Linux SDK and FNR3_TEST_BUILD to its CMake
build tree. FNR3_NATIVE_PACKAGE adds the check of a built package. Nothing here
starts the game."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
FACTORY = {'fnr3_late_frame_release': ('true', 'false'), 'fnr3_real_time_steps': ('true', 'false'),
           'fnr3_guest_queue_frames': ('2', '3'), 'fnr3_fence_wait': ('true', 'false')}
DEFINED = {'fnr3_late_frame_release': 'src/port_timing.cpp', 'fnr3_real_time_steps': 'src/port_timing.cpp',
           'fnr3_guest_queue_frames': 'patches/rexglue-sdk-fnr3-guest-queue.patch', 'fnr3_fence_wait': 'src/port_fence_wait.cpp'}
# Development probes that no package carries.
PROBES = ('FNR3_GPU_TIMING', 'Fnr3GpuTiming', 'fnr3_guest_queue_compare', 'fnr3_trace_steps')


class FactoryValues(unittest.TestCase):
    def test_declared_values(self):
        for name, (value, _) in FACTORY.items():
            with self.subTest(option=name):
                text = (ROOT / DEFINED[name]).read_text(encoding='utf-8')
                declared, = re.findall(r'REXCVAR_DEFINE_(?:BOOL|INT32)\(' + name + r', (\w+),', text)
                self.assertEqual(declared, value)

    def test_recorder_stays_off(self):
        text = (ROOT / 'src/port_menu.cpp').read_text(encoding='utf-8')
        self.assertRegex(text, r'REXCVAR_DEFINE_STRING\(fnr3_frame_trace,"",')

    def test_sources_have_no_probes(self):
        for folder in ('src', 'patches', 'tools'):
            for path in (ROOT / folder).rglob('*'):
                if path.is_file() and '__pycache__' not in path.parts:
                    text = path.read_bytes()
                    for probe in PROBES:
                        self.assertNotIn(probe.encode(), text, path.relative_to(ROOT))

    @unittest.skipUnless(os.environ.get('FNR3_NATIVE_PACKAGE'), 'set FNR3_NATIVE_PACKAGE')
    def test_package_has_the_options_and_no_probes(self):
        package = Path(os.environ['FNR3_NATIVE_PACKAGE'])
        binaries = [path.read_bytes() for path in package.iterdir() if path.name.startswith('fnr3') or path.suffix in ('.so', '.dll')]
        self.assertGreaterEqual(len(binaries), 4)
        for probe in PROBES:
            self.assertFalse(any(probe.encode() in data for data in binaries), probe)
        windows = (package / 'fnr3.exe').is_file()
        for name in FACTORY:
            if windows and name == 'fnr3_fence_wait':
                # Pacing() also reads the name on Windows. The registration description
                # and the implementation are Linux only.
                source = (ROOT / DEFINED[name]).read_text(encoding='utf-8')
                description, = re.findall(r'REXCVAR_DEFINE_BOOL\(fnr3_fence_wait,.*?\n\s*"([^"]+)"', source)
                for marker in (description.encode(), b'FNR3 fence wait active', b'Fnr3GetFenceHint'):
                    self.assertFalse(any(marker in data for data in binaries), marker)
                continue
            self.assertTrue(any(b'\0' + name.encode() + b'\0' in data for data in binaries), name)


@unittest.skipUnless(sys.platform == 'linux', 'uses the Linux SDK build')
class FactoryOptions(unittest.TestCase):
    """The real option registry with the port's own objects and the built GPU plugin."""
    @classmethod
    def setUpClass(cls):
        sdk = Path(os.environ.get('FNR3_TEST_SDK', '/nonexistent')).absolute()
        compiler, library = shutil.which('clang++'), sdk / 'out/linux-amd64/librexruntime.so'
        cls.plugin = library.with_name('librexgpu-xenos.so')
        if not compiler or not library.is_file() or not cls.plugin.is_file():
            raise unittest.SkipTest('set FNR3_TEST_SDK to a built Linux SDK and supply clang++')
        directory = tempfile.TemporaryDirectory(prefix='fnr3-factory-options-')
        cls.addClassCleanup(directory.cleanup)
        cls.home, third = Path(directory.name), sdk / 'thirdparty'
        includes = [ROOT / 'src', sdk / 'include', third / 'fmt/include', third / 'spdlog/include',
                    third / 'simde', third / 'tomlplusplus/include', third / 'sdl3/include']
        built = subprocess.run(
            [compiler, '-std=gnu++23', '-O2', '-DNDEBUG', '-march=x86-64-v2', '-Wno-everything', '-pthread', '-rdynamic',
             '-DSPDLOG_COMPILED_LIB', '-DSPDLOG_FMT_EXTERNAL', *(f'-I{path}' for path in includes),
             str(ROOT / 'tests/factory_options_contract.cpp'),
             *(str(ROOT / 'src' / name) for name in ('port_session.cpp', 'port_timing.cpp', 'port_fence_wait.cpp')),
             str(library), str(library.with_name('libspdlog.a')), str(library.with_name('libfmt.a')),
             f'-Wl,-rpath,{library.parent}', '-o', str(cls.home / 'probe')],
            capture_output=True, text=True, timeout=600)
        if built.returncode:
            raise RuntimeError(built.stderr[-6000:])

    def start(self, settings='', *options):
        config, log = self.home / 'port-settings.toml', self.home / 'runtime.log'
        log.unlink(missing_ok=True)
        config.write_text('fnr3_resolution = "1080p"\n' + settings, encoding='utf-8')
        done = subprocess.run([self.home / 'probe', self.plugin, config, log, *options], cwd=self.home,
                              capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        values = dict(line.split('=', 1) for line in done.stdout.splitlines() if line.startswith('fnr3_'))
        pacing, = re.findall(r'\[session\].* Pacing: (.*)', log.read_text(encoding='utf-8'))
        self.assertEqual(pacing, ', '.join(f'{name}={values[name]}' for name in FACTORY))
        return values

    def test_a_fresh_installation(self):
        values = self.start()
        self.assertEqual({name: values[name] for name in FACTORY}, {name: value for name, (value, _) in FACTORY.items()})
        self.assertEqual(values['fnr3_native60_beta'], 'true')
        self.assertEqual({values['fnr3_guest_queue_compare'], values['fnr3_trace_steps']}, {'(missing)'})

    def test_each_option_turns_off_alone(self):
        fresh = self.start()
        for name, (_, off) in FACTORY.items():
            for way, values in (('settings', self.start(f'{name} = {off}\n')), ('command line', self.start('', f'--{name}={off}'))):
                with self.subTest(option=name, way=way):
                    self.assertEqual(values, {**fresh, name: off})


if __name__ == '__main__':
    unittest.main()
