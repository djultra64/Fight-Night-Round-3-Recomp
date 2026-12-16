"""A lost GPU must leave its reason in runtime.log before the abort. Work by djultra64."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PATCH = (ROOT / 'patches/rexglue-sdk-fnr3-fatal-log.patch').read_text(encoding='utf-8')


class FatalLogPatch(unittest.TestCase):
    def test_reason_is_logged_before_each_abort(self):
        hunks = [h for h in re.split(r'^@@.*$', PATCH, flags=re.M) if 'rex::FatalError(' in h]
        self.assertEqual(len(hunks), 2)
        for hunk in hunks:
            self.assertLess(hunk.index('_CRITICAL('), hunk.index('rex::FatalError('))

    def test_code_that_runs_every_frame_is_untouched(self):
        # A build that also logged there measured slower on Linux, cause unproven.
        files = re.findall(r'^diff --git a/(\S+)', PATCH, flags=re.M)
        self.assertEqual(files, ['src/graphics/graphics_system.cpp', 'src/ui/presenter.cpp'])

@unittest.skipUnless(os.name == 'nt', 'Windows runtime contract')
class FatalLogRuntime(unittest.TestCase):
    """Set FNR3_TEST_SDK to a prepared SDK that has been built."""

    def test_device_loss_survives_abort_at_error_level(self):
        sdk, compiler = Path(os.environ.get('FNR3_TEST_SDK', '.')), shutil.which('clang++')
        built = sdk / 'out/win-amd64'
        if not compiler or not (built / 'rexruntime.lib').is_file():
            self.skipTest('set FNR3_TEST_SDK to a built SDK and supply clang++')
        with tempfile.TemporaryDirectory(prefix='fnr3-fatal-') as folder:
            home = Path(folder)
            shutil.copy2(built / 'rexruntime.dll', home)
            (home / 'probe.cpp').write_text(PROBE, encoding='utf-8')
            includes = [sdk / 'include', *(sdk / 'thirdparty' / name for name in
                        ('spdlog/include', 'fmt/include', 'tomlplusplus/include'))]
            subprocess.run([compiler, '-std=c++23', '-O2', '-DNDEBUG', '-DSPDLOG_FMT_EXTERNAL',
                            '-fms-runtime-lib=dll', '-nostdlib', '-Wno-everything',
                            *(f'-I{path}' for path in includes), 'probe.cpp',
                            str(built / 'rexruntime.lib'), '-o', 'probe.exe'],
                           cwd=home, check=True, timeout=300)
            log = home / 'runtime.log'
            done = subprocess.run([home / 'probe.exe', log], cwd=home, capture_output=True, timeout=60)
            self.assertEqual(done.returncode & 0xFFFFFFFF, 0xC0000409)
            self.assertIn('graphics device lost, closing the game', log.read_text(encoding='utf-8'))


PROBE = r"""
#include <rex/logging.h>
#include <rex/ui/presenter.h>
int main(int, char** argv) {
  rex::InitLogging(argv[1], spdlog::level::err);
  rex::ui::Presenter::FatalErrorHostGpuLossCallback(true, false);
}
"""


if __name__ == '__main__':
    unittest.main()
