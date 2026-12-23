"""A default launch must leave useful local evidence. Project work: djultra64.

Private: set FNR3_TEST_SDK to a prepared and built Linux SDK.
"""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class SessionWiring(unittest.TestCase):
    """Order that the running game depends on, checked in the sources."""

    def test_totals_are_written_before_guest_threads_are_terminated(self):
        app = (ROOT / 'src/fnr3_app.h').read_text(encoding='utf-8')
        closing = app[app.index('void OnClosing('):app.index('void OnShutdown(')]
        self.assertLess(closing.index('session::End()'), closing.index('TerminateTitle()'))
        started = app[app.index('void LaunchModule('):app.index('void OnClosing(')]
        self.assertLess(started.index('session::Begin('), started.index('rex::ReXApp::LaunchModule()'))

    def test_swap_path_neither_writes_nor_waits(self):
        source = (ROOT / 'src/port_session.cpp').read_text(encoding='utf-8')
        swap = source[source.index('void OnSwap()'):source.index('void End()')]
        for forbidden in ('Write(', 'info(', 'sleep', 'yield', 'mutex', 'while'):
            self.assertNotIn(forbidden, swap)


@unittest.skipUnless(sys.platform == 'linux', 'uses the Linux SDK build')
class SessionLog(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sdk, compiler = Path(os.environ.get('FNR3_TEST_SDK', '/nonexistent')).absolute(), shutil.which('clang++')
        library = sdk / 'out/linux-amd64/librexruntime.so'
        if not compiler or not library.is_file():
            raise unittest.SkipTest('set FNR3_TEST_SDK to a built Linux SDK and supply clang++')
        directory = tempfile.TemporaryDirectory(prefix='fnr3-session-')
        cls.addClassCleanup(directory.cleanup)
        cls.home = Path(directory.name)
        third = sdk / 'thirdparty'
        includes = [ROOT / 'src', sdk / 'include', third / 'fmt/include', third / 'spdlog/include',
                    third / 'tomlplusplus/include', third / 'sdl3/include']
        built = subprocess.run(
            [compiler, '-std=gnu++23', '-O2', '-DNDEBUG', '-march=x86-64-v2', '-Wno-everything', '-pthread',
             '-DSPDLOG_COMPILED_LIB', '-DSPDLOG_FMT_EXTERNAL', *(f'-I{path}' for path in includes),
             str(ROOT / 'tests/port_session_runtime.cpp'), str(ROOT / 'src/port_session.cpp'),
             str(library), str(library.with_name('libspdlog.a')), str(library.with_name('libfmt.a')),
             f'-Wl,-rpath,{library.parent}', '-o', str(cls.home / 'probe')],
            capture_output=True, text=True, timeout=600)
        if built.returncode:
            raise RuntimeError(built.stderr[-6000:])

    def session(self, *options, levels=''):
        log, config = self.home / 'runtime.log', self.home / 'port-settings.toml'
        log.unlink(missing_ok=True)
        config.write_text(levels)
        done = subprocess.run([self.home / 'probe', log, config, *options], capture_output=True, text=True,
                              cwd=self.home, timeout=120)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        return log.read_text(encoding='utf-8'), done.stdout

    def test_default_launch_keeps_startup_events_and_a_summary(self):
        text, output = self.session('--log_level=error', '--fnr3_resolution=1080p',
                                    '--fnr3_glyph_root=/srv/someone/glyphs', '--fnr3_frame_trace=C:\\x\\t.jsonl')
        print('\n' + text + output, end='')
        self.assertIn('[core] ', text)
        self.assertIn('core startup event', text)
        self.assertNotIn('gpu detail', text)
        self.assertIn('gpu failure', text)
        lines = re.findall(r'\[info\] \[session\] \[t\d+\] (.*)', text)
        self.assertEqual(lines[0], 'Game 9.8.7 {test}, preset 1080p, 60 FPS')
        self.assertRegex(lines[1], r'^System: .+, kernel .+, \d+ GiB; .+, \d+ threads$')
        self.assertRegex(lines[2], r'^Displays: (unknown|\d+x\d+ at \d+\.\d\d Hz)')  # unknown without a desktop
        self.assertIn('fnr3_resolution=1080p', lines[3])
        for private in ('someone', 'glyph_root', 'frame_trace', 'log_file'):
            self.assertNotIn(private, text)
        self.assertEqual(lines[4], 'Pacing: fnr3_real_time_steps=true, fnr3_guest_queue_frames=2')  # as registered by the probe
        self.assertRegex(lines[5], r'^All play: .* FPS \(speed .*late >25 0 >33\.4 0 >50 0 >100 0$')
        self.assertEqual(lines[6], 'Menus, scenes and loading: no frames')
        self.assertEqual(len(lines), 7)

    def test_an_explicit_choice_is_respected(self):
        text, _ = self.session('--log_level=error', levels='[log.levels]\ncore = "error"\n')
        self.assertNotIn('core startup event', text)
        self.assertIn('All play', text)
        text, _ = self.session('--log_level=critical')
        self.assertNotIn('core startup event', text)
        self.assertNotIn('gpu failure', text)
        text, _ = self.session('--log_level=off')
        self.assertEqual(text, '')

    def test_counting_a_frame_is_cheap(self):
        _, output = self.session('--log_level=error')
        # Far above the measured cost, so that a busy machine does not fail it:
        # 2 microseconds would be 0.012% of a 60 FPS frame.
        self.assertLess(float(re.search(r'ns per swap ([\d.]+)', output)[1]), 2000)


if __name__ == '__main__':
    unittest.main()
