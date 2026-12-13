"""Windowless setup and portable launch contracts. Work: djultra64."""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

SOURCE = Path(__file__).resolve().parents[1] / 'tools/port-build'
GENERATOR = """from pathlib import Path
import sys
out = Path(sys.argv[sys.argv.index('--output') + 1])
out.mkdir(parents=True, exist_ok=True)
(out / 'manifest.json').write_text('{}')
"""


class LauncherSetupTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.data = self.root / 'library folder/recompdata'
        self.package = self.root / 'package'
        self.source = self.root / 'my disc'
        (self.source / 'gui').mkdir(parents=True)
        (self.source / 'default.xex').write_bytes(b'xex')
        (self.source / 'gui/menu.big').write_bytes(b'menu')
        (self.package / 'support').mkdir(parents=True)
        for name in ('launch.py', 'install.py', 'launcher_setup.py'):
            shutil.copyfile(SOURCE / name, self.package / name)
        self.script = self.package / 'tools/frontend_overrides.py'
        (self.package / 'tools/port-input').mkdir(parents=True)
        self.script.write_text(GENERATOR)
        (self.package / 'tools/port-input/build_glyph_overrides.py').write_text(GENERATOR)
        (self.package / 'tools/port-input/original-glyph-hashes.json').write_text('{}')
        manifest = {'xex': {'size': 3, 'sha256': hashlib.sha256(b'xex').hexdigest()},
                    'iso': {'size': 3, 'sha256': hashlib.sha256(b'iso').hexdigest()},
                    'inventory_sha256': hashlib.sha256(b'default.xex:3\ngui/menu.big:4').hexdigest()}
        (self.package / 'support/input-manifest.json').write_text(json.dumps(manifest))
        self.ready = self.data / '.fnr3-ready'
        self.env = dict(os.environ, RECOMPLAUNCHER='1', RECOMPLAUNCHER_DATA=str(self.data),
                        PYTHONDONTWRITEBYTECODE='1', LOCALAPPDATA=str(self.root / 'old'),
                        XDG_CACHE_HOME=str(self.root / 'old'), XDG_DATA_HOME=str(self.root / 'old'))

    def setup_game(self, source=None, *, success=True):
        args = [sys.executable, '-B', str(self.package / 'launch.py'), '--prepare-only']
        if source:
            args.append('--game=' + str(source))
        result = subprocess.run(args, env=self.env, cwd=self.root, capture_output=True,
                                encoding='utf-8', timeout=15, stdin=subprocess.DEVNULL)
        self.assertEqual(result.returncode == 0, success, result.stdout + result.stderr)
        self.assertFalse((self.root / 'old').exists())
        return result.stdout + result.stderr

    def test_keeps_only_game_resources_and_reuses_moved_installation(self):
        (self.source / 'private.txt').write_text('mine')
        self.setup_game(self.source)
        self.assertTrue(self.ready.is_file())
        self.assertFalse((self.data / 'game-data/private.txt').exists())
        self.assertEqual((self.data / 'game-data/gui/menu.big').read_bytes(), b'menu')
        self.assertEqual(list((self.data / 'user').iterdir()), [])
        for name in ('port-overrides', 'input-glyphs'):
            for leaf in ('manifest.json', '.preparation-sha256'):
                self.assertTrue((self.data / 'cache' / name / leaf).is_file())
        self.source.rename(self.root / 'offline')
        self.data = self.data.rename(self.root / 'moved')
        self.env['RECOMPLAUNCHER_DATA'] = str(self.data)
        self.assertIn('progress 1 Already built', self.setup_game())

    def test_changed_copy_and_interrupted_generator_require_rebuild(self):
        self.setup_game(self.source)
        original = self.ready.read_bytes()
        (self.source / 'gui/menu.big').write_bytes(b'next')
        self.setup_game(self.source)
        self.assertNotEqual(original, self.ready.read_bytes())
        self.assertEqual((self.data / 'game-data/gui/menu.big').read_bytes(), b'next')
        self.script.write_text('raise SystemExit(2)')
        self.setup_game(success=False)
        self.assertFalse(self.ready.exists())
        self.script.write_text(GENERATOR)
        self.setup_game()
        self.assertTrue(self.ready.exists())

    def test_wrong_disc_incomplete_folder_and_missing_copy_are_actionable(self):
        bad = self.root / 'wrong.iso'
        bad.write_bytes(b'bad')
        (self.source / 'gui/menu.big').unlink()
        for source in (bad, self.source, None):
            self.assertIn('wrong-input game ', self.setup_game(source, success=False))
            self.assertFalse(self.ready.exists())

    def test_empty_precreated_folder_can_be_populated(self):
        (self.data / 'game-data').mkdir(parents=True)
        self.setup_game(self.source)
        self.assertTrue(self.ready.is_file())

    def test_missing_kept_file_can_be_repaired_from_a_fresh_selection(self):
        self.setup_game(self.source)
        asset = self.data / 'game-data/gui/menu.big'
        asset.unlink()
        self.setup_game(success=False)
        self.setup_game(self.source)
        self.assertEqual(asset.read_bytes(), (self.source / 'gui/menu.big').read_bytes())
        self.assertTrue(self.ready.is_file())

    def test_does_not_take_over_foreign_folder(self):
        destination = self.data / 'game-data'
        destination.mkdir(parents=True)
        (destination / 'keep').write_text('mine')
        self.setup_game(self.source, success=False)
        self.assertEqual((destination / 'keep').read_text(), 'mine')
        self.assertFalse(self.ready.exists())

    def import_iso(self):
        iso = self.root / 'my disc.iso'
        iso.write_bytes(b'iso')
        helper = self.package / ('support/extract-xiso.exe' if os.name == 'nt' else 'support/extract-xiso')
        helper.touch()
        original_run = subprocess.run
        def run(command, **kwargs):
            if command[0] != str(helper):
                return original_run(command, **kwargs)
            self.assertEqual(command[1:4], ['-x', '-q', '-d'])
            self.assertEqual(command[5], str(iso))
            shutil.copytree(self.source, command[4])
            return subprocess.CompletedProcess(command, 0)
        spec = importlib.util.spec_from_file_location('fixture_iso', self.package / 'launch.py')
        launch = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(launch)
        with patch.dict(os.environ, self.env), patch.object(sys, 'path', [str(self.package), *sys.path]), \
                patch.object(subprocess, 'run', side_effect=run):
            self.assertEqual(launch.main(['--prepare-only', '--game=' + str(iso)]), 0)
        return iso

    def test_iso_retained_without_global_lock_and_rebuilt_after_cache_loss(self):
        iso = self.import_iso()
        self.assertFalse(list(self.data.rglob('.install.lock')))
        self.assertFalse(list(self.data.rglob('installation.json')))
        iso.unlink()
        (self.data / 'cache/input-glyphs/manifest.json').unlink()
        self.setup_game()
        self.assertTrue((self.data / 'cache/input-glyphs/manifest.json').is_file())

    def test_play_refuses_stale_setup_after_generator_change(self):
        self.setup_game(self.source)
        self.script.write_text('raise SystemExit(1)')
        result = subprocess.run([sys.executable, '-B', str(self.package / 'launch.py')],
                                env=self.env, cwd=self.root, capture_output=True, encoding='utf-8')
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(self.ready.exists())
        self.assertIn('Easy Setup', result.stderr)

    def test_no_ready_marker_when_a_selected_folder_has_links(self):
        self.setup_game(self.source)
        menu = self.source / 'gui/menu.big'
        menu.rename(self.root / 'original')
        try:
            menu.symlink_to(self.root / 'original')
        except OSError:
            os.link(self.root / 'original', menu)
        self.assertIn('wrong-input game ', self.setup_game(self.source, success=False))
        self.assertFalse(self.ready.exists())

    def test_interrupted_swap_recovers_with_or_without_new_copy(self):
        self.setup_game(self.source)
        data = self.data / 'game-data'
        backup = self.data / '.fnr3-previous'
        self.ready.unlink()
        data.rename(backup)
        self.setup_game()
        self.assertTrue(data.is_dir())
        self.ready.unlink()
        shutil.copytree(data, backup)
        (self.source / 'gui/menu.big').write_bytes(b'next')
        self.setup_game(self.source)
        self.assertEqual((data / 'gui/menu.big').read_bytes(), b'next')

    def test_wrong_retail_asset_is_reported_as_wrong_input(self):
        self.script.write_text("raise ValueError('unsupported retail resource SHA256: menu.big')")
        self.assertIn('wrong-input game ', self.setup_game(self.source, success=False))
        self.assertFalse(self.ready.exists())

    def test_rejected_replacement_preserves_last_working_copy(self):
        self.setup_game(self.source)
        (self.source / 'gui/menu.big').write_bytes(b'junk')
        self.script.write_text("raise ValueError('unsupported retail resource SHA256: menu.big')")
        self.setup_game(self.source, success=False)
        self.assertFalse(self.ready.exists())
        self.assertEqual((self.data / 'game-data/gui/menu.big').read_bytes(), b'menu')

    def test_refuses_incomplete_iso_output_before_publishing(self):
        (self.source / 'gui/menu.big').unlink()
        with self.assertRaisesRegex(ValueError, 'Extraction'):
            self.import_iso()
        self.assertFalse(self.ready.exists())
        self.assertFalse((self.data / 'game-data').exists())

    def test_refuses_relative_data_path_without_fallback(self):
        self.env['RECOMPLAUNCHER_DATA'] = 'relative'
        self.assertIn('RECOMPLAUNCHER_DATA', self.setup_game(self.source, success=False))
        self.assertFalse((self.root / 'relative').exists())

    def test_play_uses_managed_paths_and_respects_saved_window_mode(self):
        self.setup_game(self.source)
        spec = importlib.util.spec_from_file_location('fixture_launch', self.package / 'launch.py')
        launch = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(launch)
        self.env['RECOMPLAUNCHER_MODE'] = 'bigpicture'
        def child(command, **kwargs):
            self.assertIn('--user_data_root=' + str(self.data / 'user'), command)
            self.assertIn('--cache_root=' + str(self.data / 'cache'), command)
            self.assertIn('--game_data_root=' + str(self.data / 'game-data'), command)
            log = Path(next(arg.split('=', 1)[1] for arg in command if arg.startswith('--log_file=')))
            self.assertEqual(log.parent, self.data / 'logs')
            if sys.platform.startswith('linux'):
                self.assertEqual(kwargs['env']['XDG_CACHE_HOME'], str(self.data / 'cache'))
            log.write_text('attempt')
            return subprocess.CompletedProcess(command, 0)
        settings = self.data / 'user/port-settings.toml'
        with patch.dict(os.environ, self.env), patch.object(sys, 'argv', ['launch.py']), \
                patch.object(sys, 'path', [str(self.package), *sys.path]), \
                patch.object(subprocess, 'run', side_effect=child):
            self.assertEqual(launch.main(), 0)
            self.assertIn('fnr3_fullscreen = true', settings.read_text())
            settings.write_text('fnr3_fullscreen = false\n')
            self.assertEqual(launch.main(), 0)
            self.assertEqual(settings.read_text(), 'fnr3_fullscreen = false\n')


if __name__ == '__main__':
    unittest.main()
