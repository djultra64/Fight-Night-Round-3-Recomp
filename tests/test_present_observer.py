"""World steps and presented images reach the frame recorder. Work by djultra64.

Private: set FNR3_TEST_SDK to a prepared and built Linux SDK. Nothing here starts
the game, opens a window or uses a GPU."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(sys.platform == 'linux', 'uses the Linux SDK build')
class PresentObserver(unittest.TestCase):
    def test_real_presenter_and_guest_hooks(self):
        sdk = Path(os.environ.get('FNR3_TEST_SDK', '/nonexistent')).absolute()
        compiler, library = shutil.which('clang++'), sdk / 'out/linux-amd64/librexruntime.so'
        if not compiler or not library.is_file():
            self.skipTest('set FNR3_TEST_SDK to a built Linux SDK and supply clang++')
        third = sdk / 'thirdparty'
        includes = [ROOT / 'src', sdk / 'include', third / 'fmt/include', third / 'spdlog/include',
                    third / 'simde', third / 'tomlplusplus/include', third / 'imgui',
                    third / 'sdl3/include']
        with tempfile.TemporaryDirectory(prefix='fnr3-present-observer-') as directory:
            probe, output = Path(directory, 'probe'), Path(directory, 'frames.jsonl')
            built = subprocess.run(
                [compiler, '-std=gnu++23', '-O2', '-DNDEBUG', '-march=x86-64-v2', '-Wno-everything', '-pthread',
                 '-DSPDLOG_COMPILED_LIB', '-DSPDLOG_FMT_EXTERNAL', *(f'-I{path}' for path in includes),
                 str(ROOT / 'tests/present_observer_contract.cpp'), str(ROOT / 'src/port_frame_times.cpp'),
                 str(ROOT / 'src/port_session.cpp'),  # the swap hook also feeds the session summary
                 str(library), str(library.with_name('libspdlog.a')), str(library.with_name('libfmt.a')),
                 f'-Wl,-rpath,{library.parent}', '-o', str(probe)], capture_output=True, text=True, timeout=600)
            self.assertEqual(built.returncode, 0, built.stderr[-6000:])
            done = subprocess.run([probe, output], capture_output=True, text=True, timeout=60)
            self.assertEqual(done.returncode, 0, done.stdout + done.stderr)
            swaps = [json.loads(line) for line in output.read_text().splitlines()]
            head, *rows = [json.loads(line) for line in output.with_name('frames.signals.jsonl').read_text().splitlines()]
        self.assertEqual({row['type'] for row in swaps[1:]}, {'sample'})
        self.assertEqual([row['world_step'] for row in rows if row['type'] == 'swap'], [1, 2, 3, 3, 3])
        # A replay runs the simulation outside the world frame. It is a new image all the same.
        self.assertEqual([row['replay_step'] for row in rows if row['type'] == 'swap'], [0, 0, 0, 0, 1])
        self.assertEqual(head['replay_steps'], 1)
        self.assertEqual([row['image'] for row in rows if row['type'] == 'present'], [2, 3, 4, 4, 5, 6, 8, 8, 10])
        self.assertEqual((head['world_steps'], head['swaps']['total'], head['presents']['total']), (3, 5, 9))


if __name__ == '__main__':
    unittest.main()
