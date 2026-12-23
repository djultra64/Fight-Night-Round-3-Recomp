"""Real time steps against the title's own pass, clocks and input. Work by djultra64.

Private: set FNR3_TEST_SDK to a prepared and built Linux SDK and FNR3_TEST_BUILD to
its build directory. The generated game code is read from there and never leaves the
temporary folder. Nothing here starts the game."""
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
ORIGINAL = ('820F5DB0', '820F6178', '820F6408', '8226F558', '8226F2C0', '824C57A0', '821D18D8', '821D1978', '8217E588',
            '821820C8', '82254BE8', '82203A68', '82218AC0', '82226B08', '822260E8', '82226158', '82230598', '8220CA18', '8237A9B8', '82387E08')
TRANSFORMED = ('8226E838', '82265A20', '82223260', '820F61F8', '8226F878', '82203AD0')
SAVES = tuple(f'__{kind}gprlr_{n}' for n in (23, 24, 26, 28, 29) for kind in ('save', 'rest'))
# Every other call of those functions. The contract gives the first group a body,
# the second only leaves a mark in the call log and any other name aborts.
MODELLED = '''820ED390 8228A688 8229B448 822990D8 82203970 822039E8 82218D48 82216700 8221D0E8 822188E0 82218878 8221B1D8
822490E8 82243660 8251B628 826DD188 8226FB40 8251A9F0 8251A9F8 8251AA38 826FC370 821EE228 82301E48 8228AE78 82201FB8
8226D988'''.split()
MARKED = '''821D1B58 8226EFD0 823560B0 82356178 82302FE8 82182240 82206CF0 821F03F8 823251D8 821F0658 822174F8 822170C8 821EE3E8
82218478 82218940 821EE4F0 82222A28 82222D58 82374500 82372D30 8222D858 8222F148 82224578 8211F588 826DED98 82404DE0
8224AE50 826DD950'''.split()
IMPORTS = {'__imp__KeGetCurrentProcessType', '__imp__KeAcquireSpinLockAtRaisedIrql', '__imp__KeReleaseSpinLockFromRaisedIrql'}


def extract(folder, wanted):
    found, pattern = {}, re.compile(r'^DEFINE_REX_FUNC\((%s)\) \{.*?^\}$' % '|'.join(wanted), re.M | re.S)
    for path in sorted(folder.glob('fnr3_recomp.*.cpp')):
        for match in pattern.finditer(path.read_text(encoding='utf-8')):
            if match[1] in found:
                raise ValueError('duplicate guest function ' + match[1])
            found[match[1]] = match[0]
    if set(wanted) != set(found):
        raise ValueError('missing guest functions ' + ' '.join(sorted(set(wanted) - set(found))))
    return found


@unittest.skipUnless(sys.platform == 'linux', 'uses the Linux SDK build')
class RealTimeSteps(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sdk = Path(os.environ.get('FNR3_TEST_SDK', '/nonexistent')).absolute()
        build = Path(os.environ.get('FNR3_TEST_BUILD', '/nonexistent')).absolute() / 'native60-generated'
        project, compiler = sdk.parent / 'project', shutil.which('clang++')
        library = sdk / 'out/linux-amd64/librexruntime.so'
        if not compiler or not library.is_file() or not build.is_dir():
            raise unittest.SkipTest('set FNR3_TEST_SDK and FNR3_TEST_BUILD to a built Linux port and supply clang++')
        directory = tempfile.TemporaryDirectory(prefix='fnr3-real-time-steps-')
        cls.addClassCleanup(directory.cleanup)
        cls.home = Path(directory.name)
        real = extract(project / 'generated/default', [f'sub_{x}' for x in ORIGINAL] + list(SAVES))
        real |= extract(build, [f'sub_{x}' for x in TRANSFORMED])
        body = '\n'.join(real.values())
        calls = {x for x in re.findall(r'^\s*(\w+)\(ctx, base\);', body, re.M) if x not in real}
        known = {f'sub_{x}' for x in MODELLED + MARKED} | IMPORTS
        if missing := known - calls:
            raise ValueError('no longer called: ' + ' '.join(sorted(missing)))
        lines = [f'DECLARE_REX_FUNC({name});' for name in sorted(real)]
        lines += [f'REX_EXTERN(sub_{x}) {{ Mark(0x{x}, ctx.r3.u32); }}' for x in MARKED]
        lines += [f'REX_EXTERN({name}) {{ Fail("{name}"); }}' for name in sorted(calls - known)]
        (cls.home / 'guest_functions.inc').write_text('\n'.join(lines) + '\n' + body, encoding='utf-8')
        third = sdk / 'thirdparty'
        includes = [cls.home, ROOT / 'src', project, sdk / 'include', third / 'fmt/include', third / 'spdlog/include',
                    third / 'simde', third / 'tomlplusplus/include', third / 'sdl3/include']
        cls.probe = cls.home / 'probe'
        built = subprocess.run(
            [compiler, '-std=gnu++23', '-O2', '-DNDEBUG', '-march=x86-64-v2', '-Wno-everything', '-pthread',
             '-DSPDLOG_COMPILED_LIB', '-DSPDLOG_FMT_EXTERNAL', *(f'-I{path}' for path in includes),
             str(ROOT / 'tests/real_time_steps_contract.cpp'),
             *(str(ROOT / 'src' / name) for name in ('port_timing.cpp', 'port_frame_times.cpp', 'port_session.cpp')),
             str(library), str(library.with_name('libspdlog.a')), str(library.with_name('libfmt.a')),
             f'-Wl,-rpath,{library.parent}', '-o', str(cls.probe)], capture_output=True, text=True, timeout=600)
        if built.returncode:
            raise RuntimeError(built.stderr[-6000:])

    def run_probe(self, *arguments):
        done = subprocess.run([self.probe, *arguments], capture_output=True, text=True, timeout=300)
        self.assertEqual(done.returncode, 0, done.stdout[-4000:] + done.stderr[-4000:])
        print(f'\n[{arguments[0]}]\n{done.stdout}', end='')

    def test_sustained_60_is_the_previous_version(self): self.run_probe('sustained')
    def test_two_steps_are_the_original_30_hz_pass(self): self.run_probe('original')
    def test_slow_images_keep_real_time(self): self.run_probe('slow')
    def test_late_images_and_stops(self): self.run_probe('late')
    def test_an_hour_of_drifting_blanks(self): self.run_probe('hour')
    def test_a_hitch_behind_the_queue_adds_no_step(self): self.run_probe('hitch')
    def test_entering_a_fight_adds_no_step(self): self.run_probe('entry')
    def test_other_scenes_keep_their_own_pass(self): self.run_probe('scenes')

    def test_signals_count_steps_and_the_round_clock(self):
        path = self.home / 'frames.jsonl'
        self.run_probe('signals', path)
        head, *rows = map(json.loads, path.with_name('frames.signals.jsonl').read_text().splitlines())
        swaps = [row for row in rows if row['type'] == 'swap']
        steps = [row['world_step'] for row in swaps]
        self.assertEqual({y - x for x, y in zip(steps, steps[1:])}, {1, 2})
        clock = [row['round_ticks'] for row in swaps]
        self.assertEqual([x - y for x, y in zip(clock, clock[1:])], [y - x for x, y in zip(steps, steps[1:])])
        doubles = sum(y - x == 2 for x, y in zip([0] + steps, steps))
        self.assertEqual((head['real_time_steps']['passes'], head['real_time_steps']['doubles']), (len(swaps), doubles))
        self.assertEqual([row['gameplay_steps'] for row in swaps], [y - x for x, y in zip([0] + steps, steps)])
        lost = [row['lost_blanks'] for row in swaps]
        self.assertEqual(lost, sorted(lost))
        # No image takes a second step before some image lost a blank.
        extra = [step - image - 1 for image, step in enumerate(steps)]
        self.assertTrue(all(0 <= x <= y for x, y in zip(extra, lost)))
        self.assertLessEqual(head['real_time_steps']['lost_blanks'] - doubles, 3)


if __name__ == '__main__':
    unittest.main()
