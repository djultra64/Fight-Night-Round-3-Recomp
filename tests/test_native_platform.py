"""Exercise the SDK-free native launcher process boundary. Work by djultra64."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'tools/native-launcher'
SOURCE = ROOT / 'tests/native_launcher_platform.cpp'


class NativePlatformTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        windows = os.name == 'nt'
        if not windows and sys.platform != 'linux':
            raise unittest.SkipTest('The launcher targets Windows and Linux')
        compilers = ('cl', 'clang-cl', 'g++') if windows else ('g++', 'clang++')
        compiler = next((path for name in compilers if (path := shutil.which(name))), None)
        if not compiler:
            raise unittest.SkipTest('Set up a C++20 compiler to run the launcher contracts')
        scratch = tempfile.TemporaryDirectory()
        cls.addClassCleanup(scratch.cleanup)
        cls.scratch = Path(scratch.name)
        cls.binary = cls.scratch / ('native-platform.exe' if windows else 'native-platform')
        if windows and Path(compiler).stem.lower() in ('cl', 'clang-cl'):
            command = [compiler, '/nologo', '/std:c++20', '/EHsc', '/W4', '/WX', '/utf-8',
                       '/I', PLATFORM, SOURCE, PLATFORM / 'platform.cpp', '/Fe:' + str(cls.binary),
                       'Comdlg32.lib']
        else:
            command = [compiler, '-std=c++20', '-Wall', '-Wextra', '-Werror', '-I', PLATFORM,
                       SOURCE, PLATFORM / 'platform.cpp', '-o', cls.binary]
            if windows:
                command.extend(('-municode', '-lcomdlg32'))
        subprocess.run(command, cwd=cls.scratch, check=True, timeout=120)

    def test_child_arguments_environment_working_directory_status_and_streams(self):
        result = subprocess.run([self.binary], cwd=self.scratch, capture_output=True, timeout=15)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))
        self.assertIn(b'normal stdout', result.stdout)
        self.assertIn(b'normal stderr', result.stderr)
        self.assertIn(b'quiet stderr', result.stderr)
        self.assertNotIn(b'quiet stdout', result.stdout)

    @unittest.skipUnless(sys.platform == 'linux', 'Linux desktop selector contract')
    def test_desktop_picker_path_fallback_and_cancellation(self):
        with tempfile.TemporaryDirectory(dir=self.scratch) as directory:
            for name in ('zenity', 'kdialog'):
                (Path(directory) / name).symlink_to(self.binary)
            env = {**os.environ, 'PATH': directory, 'DISPLAY': ':0'}
            for fixture, program in (('select', 'zenity'), ('fallback', 'kdialog')):
                with self.subTest(fixture=fixture):
                    env['FNR3_PLATFORM_PICKER_RESULT'] = fixture
                    result = subprocess.run([self.binary, '--choose'], env=env, capture_output=True, timeout=15)
                    self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))
                    self.assertIn(f'picked=/tmp/{program} & habitación.iso \n'.encode(), result.stdout)
            env['FNR3_PLATFORM_PICKER_RESULT'] = 'cancel'
            result = subprocess.run([self.binary, '--choose'], env=env, capture_output=True, timeout=15)
            self.assertEqual(result.returncode, 1, result.stderr.decode(errors='replace'))
            self.assertIn(b'cancelled', result.stderr)
            unusable = Path(directory) / 'zenity'
            unusable.unlink()
            unusable.write_bytes(b'Missing interpreter header\n')
            unusable.chmod(0o755)
            env['FNR3_PLATFORM_PICKER_RESULT'] = 'select'
            result = subprocess.run([self.binary, '--choose'], env=env, capture_output=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))
            self.assertIn('picked=/tmp/kdialog & habitación.iso \n'.encode(), result.stdout)

    @unittest.skipUnless(sys.platform == 'linux', 'Linux headless selector contract')
    def test_no_desktop_or_terminal_suggests_explicit_iso(self):
        env = {**os.environ, 'DISPLAY': '', 'WAYLAND_DISPLAY': ''}
        result = subprocess.run([self.binary, '--choose'], env=env, stdin=subprocess.DEVNULL,
                                capture_output=True, timeout=15)
        self.assertEqual(result.returncode, 1, result.stderr.decode(errors='replace'))
        self.assertIn(b'--iso', result.stderr)

    @unittest.skipUnless(sys.platform == 'linux', 'Linux terminal selector contract')
    def test_terminal_accepts_a_quoted_iso_path(self):
        import pty

        env = {**os.environ, 'DISPLAY': '', 'WAYLAND_DISPLAY': ''}
        master, slave = pty.openpty()
        try:
            os.write(master, '  "/tmp/esquina á &.iso"  \n'.encode())
            result = subprocess.run([self.binary, '--choose'], env=env, stdin=slave,
                                    capture_output=True, timeout=15)
        finally:
            os.close(slave)
            os.close(master)
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors='replace'))
        self.assertIn('picked=/tmp/esquina á &.iso\n'.encode(), result.stdout)


if __name__ == '__main__':
    unittest.main()
