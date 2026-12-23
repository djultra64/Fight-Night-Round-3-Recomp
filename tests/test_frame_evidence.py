"""The measuring trace and the local session summary must agree and not repeat work. By djultra64.

Private: set FNR3_TEST_SDK to a prepared and built Linux SDK. Nothing here starts the game."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(sys.platform == 'linux', 'uses the Linux SDK build')
class FrameEvidence(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sdk = Path(os.environ.get('FNR3_TEST_SDK', '/nonexistent')).absolute()
        compiler, library = shutil.which('clang++'), sdk / 'out/linux-amd64/librexruntime.so'
        if not compiler or not library.is_file():
            raise unittest.SkipTest('set FNR3_TEST_SDK to a built Linux SDK and supply clang++')
        directory = tempfile.TemporaryDirectory(prefix='fnr3-frame-evidence-')
        cls.addClassCleanup(directory.cleanup)
        cls.home, third = Path(directory.name), sdk / 'thirdparty'
        includes = [ROOT / 'src', sdk / 'include', third / 'fmt/include', third / 'spdlog/include',
                    third / 'simde', third / 'tomlplusplus/include', third / 'sdl3/include']
        built = subprocess.run(
            [compiler, '-std=gnu++23', '-O2', '-DNDEBUG', '-march=x86-64-v2', '-Wno-everything', '-pthread',
             '-DSPDLOG_COMPILED_LIB', '-DSPDLOG_FMT_EXTERNAL', *(f'-I{path}' for path in includes),
             str(ROOT / 'tests/frame_evidence_contract.cpp'),
             *(str(ROOT / 'src' / name) for name in ('port_frame_times.cpp', 'port_session.cpp', 'port_timing.cpp')),
             str(library), str(library.with_name('libspdlog.a')), str(library.with_name('libfmt.a')),
             f'-Wl,-rpath,{library.parent}', '-o', str(cls.home / 'probe')],
            capture_output=True, text=True, timeout=600)
        if built.returncode:
            raise RuntimeError(built.stderr[-6000:])

    def session(self, mode):
        home = self.home / mode
        home.mkdir()
        (home / 'port-settings.toml').write_text('[log.levels]\ncore = "info"\n')
        done = subprocess.run([self.home / 'probe', home / 'frames.jsonl', home / 'runtime.log', home / 'port-settings.toml',
                               mode], cwd=home, capture_output=True, text=True, timeout=120)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
        log = (home / 'runtime.log').read_text(encoding='utf-8')
        print(f'\n[{mode}] {done.stdout}{log}', end='')
        self.assertEqual(log.count('late frame release active'), 1)
        self.assertEqual(len(re.findall(r'\[session\]', log)), 8)  # 5 at launch, 1 for the stretch, 2 totals
        self.assertEqual(log.count('Play 1'), 1)
        self.assertIn('Pacing: fnr3_late_frame_release=true, fnr3_real_time_steps=true\n', log)  # as they ship
        return {path.name for path in home.iterdir()} - {'port-settings.toml'}, log

    def test_summary_works_alone(self):
        files, _ = self.session('quiet')
        self.assertEqual(files, {'runtime.log'})

    def test_both_describe_the_same_swaps(self):
        files, log = self.session('record')
        self.assertEqual(files, {'runtime.log', 'frames.jsonl', 'frames.signals.jsonl'})
        read = lambda name: [json.loads(line) for line in (self.home / 'record' / name).read_text().splitlines()]
        head, *samples = read('frames.jsonl')
        signals, *rows = read('frames.signals.jsonl')
        swaps = [row for row in rows if row['type'] == 'swap']
        images = [row['image'] for row in rows if row['type'] == 'present']
        # One record per swap in each file and none lost to the other observer.
        self.assertEqual((head['total_samples'], len(samples), len(swaps)), (981, 981, 981))
        self.assertEqual([row['steady_ns'] for row in samples], [row['steady_ns'] for row in swaps])
        for counts in (signals['swaps'], signals['presents']):
            self.assertEqual((counts['overwritten'], counts['contention_drops']), (0, 0))
        self.assertEqual((signals['world_steps'], images), (721, sorted(set(images))))
        # The replay after it advances on its own counter, one step per swap.
        self.assertEqual((signals['replay_steps'], [row['replay_step'] for row in swaps]),
                         (100, [0] * 781 + list(range(1, 101)) + [100] * 100))
        # The stretch in the log is the same set of intervals as the trace.
        play = [swaps[i]['steady_ns'] - swaps[i - 1]['steady_ns'] for i in range(62, 781)]
        self.assertTrue(all(swaps[i]['world_step'] == swaps[i - 1]['world_step'] + 1 for i in range(62, 781)))
        text = re.search(r'Play 1: ([\d.]+) s, ([\d.]+) FPS .* max ([\d.]+), late >25 (\d+) .*, from (\d+) s after launch', log)
        self.assertAlmostEqual(float(text[1]), sum(play) / 1e9, delta=.06)
        self.assertAlmostEqual(float(text[2]), len(play) / sum(play) * 1e9, delta=.02)
        self.assertAlmostEqual(float(text[3]), max(play) / 1e6, delta=.05)
        self.assertAlmostEqual(int(text[5]), 1, delta=1)
        self.assertEqual(int(text[4]), sum(ns > 25_000_000 for ns in play))


if __name__ == '__main__':
    unittest.main()
