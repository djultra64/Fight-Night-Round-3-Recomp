"""Exercise the C++ in the shipping presentation patch. Work by djultra64."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PATCH = (ROOT / 'patches/rexglue-sdk-fnr3-presentation.patch').read_text(encoding='utf-8')


class PresentationTests(unittest.TestCase):
    def test_order_of_wait_and_acquisition(self):
        paint = PATCH.split('void WindowSDL::HandlePaintEvent() {', 1)[1].split('diff --git', 1)[0]
        self.assertLess(paint.index('SDL_DelayPrecise'), paint.index('paint_pending_.store(false'))
        self.assertLess(paint.index('paint_pending_.store(false'), paint.index('OnPaint();'))
        self.assertNotIn('RequestPaint', paint)

    def test_deadlines_and_dialogs(self):
        compiler = shutil.which('clang++') or shutil.which('g++')
        if not compiler:
            self.skipTest('Set up a C++20 compiler to run the native policy contracts')
        header = PATCH.split('+++ b/include/rex/ui/fnr3_present_policy.h\n', 1)[1].split('diff --git', 1)[0]
        payload = ''.join(line[1:] for line in header.splitlines(True) if line.startswith('+'))
        overlay = PATCH.split('+++ b/src/ui/imgui_drawer.cpp\n', 1)[1]
        decision = overlay[overlay.index('+  const bool idle_toast'):]
        dialog = '\n'.join(line[1:] for line in decision.splitlines()
                           if line.startswith(('+', ' ')) and line != ' }')
        self.assertIn('RequestUIPaintFromUIThread()', dialog)
        with tempfile.TemporaryDirectory() as folder:
            tmp = Path(folder)
            h = tmp / 'rex/ui/fnr3_present_policy.h'
            h.parent.mkdir(parents=True)
            h.write_text(payload, encoding='utf-8')
            (tmp / 'dialogs.cpp').write_text(DIALOG_TEST.replace('// DRAWER', dialog), encoding='utf-8')
            for source in (ROOT / 'tests/port_present_policy.cpp', tmp / 'dialogs.cpp',
                           ROOT / 'tests/port_graphics_contract.cpp'):
                with self.subTest(source=source.name):
                    out = tmp / (source.stem + ('.exe' if os.name == 'nt' else ''))
                    subprocess.run([compiler, '-std=c++20', '-O2', '-I', tmp, '-I', ROOT / 'src',
                                    source, '-o', out], cwd=tmp, check=True)
                    subprocess.run([out], cwd=tmp, check=True)


DIALOG_TEST = r"""
#include <cassert>
#include <vector>
struct Dialog { virtual ~Dialog() = default; };
struct AchievementToastDialog : Dialog {};
struct Data { int TotalVtxCount; };
struct Presenter { int count = 0; void RequestUIPaintFromUIThread() { ++count; } };
int requests(std::vector<Dialog*> dialogs_, int vertices, bool detached = false) {
    Presenter host;
    Presenter* presenter_ = detached ? nullptr : &host;
    Data data{vertices};
    Data* draw_data = &data;
    // DRAWER
    return host.count;
}
int main() {
    AchievementToastDialog toast;
    Dialog menu;
    assert(requests({}, 0) == 0);
    assert(requests({&toast}, 0) == 0);
    assert(requests({&toast}, 12) == 1);
    assert(requests({&toast, &menu}, 0) == 1);
    assert(requests({&menu}, 0) == 1);
    assert(requests({&menu}, 12, true) == 0);
}
"""
