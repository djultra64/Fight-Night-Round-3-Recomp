"""Run the compiled launcher with synthetic inputs and no Python on its PATH. Work by djultra64."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

BUILD = os.environ.get('FNR3_LAUNCHER_TEST_BIN')
EXE = '.exe' if os.name == 'nt' else ''


@unittest.skipUnless(BUILD, 'Build tools/native-launcher with FNR3_LAUNCHER_TESTS=ON')
class NativeLauncher(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.package = self.root / 'Boxeo y café'
        self.data = self.root / 'recompdata'
        self.game = self.root / 'my disc'
        self.launcher = self.package / ('fnr3-launcher' + EXE)
        self.user = self.root / 'local player'
        self.cache = self.root / 'local cache'
        (self.game / 'gui').mkdir(parents=True)
        (self.game / 'default.xex').write_bytes(b'xex')
        (self.game / 'gui/menu.big').write_bytes(b'menu')
        (self.package / 'support').mkdir(parents=True)
        for binary, name in [('setup-fixture', self.launcher), ('child-fixture', self.package / ('fnr3' + EXE)),
                             ('child-fixture', self.package / 'support' / ('extract-xiso' + EXE))]:
            shutil.copy2(Path(BUILD) / (binary + EXE), name)
        self.manifest = self.package / 'support/input-manifest.json'
        self.manifest.write_text(json.dumps({
            'xex': {'size': 3, 'sha256': hashlib.sha256(b'xex').hexdigest()},
            'iso': {'size': 3, 'sha256': hashlib.sha256(b'iso').hexdigest()},
            'inventory_sha256': hashlib.sha256(b'default.xex:3\ngui/menu.big:4').hexdigest()}))
        (self.package / 'support/original-glyph-hashes.json').write_text('{}')
        self.state = self.root / 'child.json'
        self.ready = self.data / '.fnr3-ready'
        self.env = {k: v for k, v in os.environ.items() if not k.startswith(('PYTHON', 'RECOMPLAUNCHER', 'FNR3_'))}
        self.env.update(PATH=str(self.root / 'empty'), HOME=str(self.root / 'home'), USERPROFILE=str(self.root / 'home'),
                        XDG_DATA_HOME=str(self.root / 'xdg'), XDG_CACHE_HOME=str(self.root / 'xdg-cache'),
                        LOCALAPPDATA=str(self.root / 'local'), FNR3_TEST_OUT=str(self.state))
        self.paths = ['--user-data-root', self.user, '--cache-root', self.cache]

    def launch(self, *args, managed=False, status=0, extra=None):
        env = self.env.copy()
        if managed:
            env.update(RECOMPLAUNCHER='1', RECOMPLAUNCHER_DATA=str(self.data))
        env.update(extra or {})
        result = subprocess.run([self.launcher, *args], cwd=self.root, env=env, stdin=subprocess.DEVNULL,
                                capture_output=True, encoding='utf-8', errors='replace', timeout=30)
        self.assertEqual(result.returncode, status, result.stdout + '\n' + result.stderr)
        return result.stdout + result.stderr

    def setup_game(self, source=None, status=0):
        return self.launch('--prepare-only', *(['--game=' + str(source)] if source else []),
                           managed=True, status=status)

    def test_standalone_register_and_restart_with_diagnostics(self):
        self.launch('--install', '--game-data-root', self.game, '--user-data-root', self.user)
        self.assertFalse(self.state.exists())
        self.assertEqual(json.loads((self.user / 'installation.json').read_bytes())['game_data_root'], str(self.game))
        self.launch(*self.paths, '--prepare-only')
        self.assertFalse(self.state.exists())
        self.launch(*self.paths, '--diagnostics', '--', '--setting=two words', '--fnr3_frame_rate=30',
                    extra={'FNR3_TEST_RESTART': '1'})
        rows = json.loads(self.state.read_bytes())
        self.assertEqual(len(rows), 2)
        for row in rows:
            self.assertIn('--log_level=info', row['args'])
            self.assertIn('--setting=two words', row['args'])
            self.assertIn('--fnr3_frame_rate=30', row['args'])
            self.assertIn('--game_data_root=' + str(self.game), row['args'])
            self.assertTrue(Path(row['diagnostics']).is_dir())
        receipts = [json.loads(f.read_bytes()) for f in sorted((self.user / 'logs').rglob('attempt.json'))]
        self.assertEqual([r['returncode'] for r in receipts], [42, 0])
        self.assertEqual([r['status'] for r in receipts], ['restart_requested', 'finished'])
        self.assertNotEqual(receipts[0]['runtime_log'], receipts[1]['runtime_log'])

    def test_failed_session_leaves_evidence_without_personal_paths(self):
        (self.package / 'package-manifest.json').write_text(json.dumps({'version': '9.8.7'}))
        digest = hashlib.sha256((self.package / 'package-manifest.json').read_bytes()).hexdigest()[:12]
        self.user = self.root / 'home/player one/data'
        self.paths = ['--user-data-root', self.user, '--cache-root', self.cache]
        first = '[2026-12-22 10:00:01.000] [error] [core] [t1] Cannot open ' + str(self.root / 'home/player one/x')
        text = ('[2026-12-22 10:00:00.000] [info] [session] [t1] Game\n' + first + '\n'
                '[2026-12-22 10:00:02.000] [critical] [core] [t1] [FATAL] Call to invalid or unregistered '
                'function at guest address 0x8268A178\n')
        self.launch(*self.paths, '--game-data-root', self.game, status=134, extra={'FNR3_TEST_LOG': text, 'FNR3_TEST_EXIT': '134'})
        (attempt,) = (self.user / 'logs').glob('*/attempt-01')
        self.assertEqual(sorted(p.name for p in attempt.iterdir()), ['attempt.json', 'runtime.log'])
        lines = (attempt / 'runtime.log').read_text(encoding='utf-8').splitlines()
        self.assertIn('[info] [launcher] Fight Night Round 3 Recomp 9.8.7, package ' + digest, lines[0])
        self.assertTrue(lines[0].endswith(', attempt 1'))
        clean = first.replace(str(self.root / 'home'), '~')
        self.assertEqual(lines[2], clean)
        self.assertIn('0x8268A178', lines[3])
        self.assertIn(' Game ended with ' + ('code' if os.name == 'nt' else 'signal 6 (abort)'), lines[4])
        self.assertTrue(lines[4].endswith('First error: ' + clean))
        record = json.loads((attempt / 'attempt.json').read_bytes())
        self.assertEqual((record['returncode'], record['first_error']), (134, clean))
        self.assertTrue(record['runtime_log'].startswith('~'))
        for file in attempt.iterdir():
            self.assertNotIn(str(self.root / 'home'), file.read_text(encoding='utf-8'))

    def test_clean_session_reports_no_error(self):
        self.launch(*self.paths, '--game-data-root', self.game)
        (log,) = (self.user / 'logs').rglob('runtime.log')
        first, last = log.read_text(encoding='utf-8').splitlines()
        self.assertIn('unknown package', first)
        self.assertRegex(last, r'Game ended with code 0 after \d+\.\d s\. First error: none$')

    def test_managed_reuse_after_source_removed_and_migration(self):
        (self.game / 'unrelated.txt').write_text('personal')
        self.assertIn('progress 1 Ready', self.setup_game(self.game))
        self.assertFalse((self.data / 'game-data/unrelated.txt').exists())
        self.game.rename(self.root / 'offline')
        self.data = self.data.rename(self.root / 'moved library')
        self.assertIn('progress 1 Already built', self.setup_game())
        self.assertIn('progress 1 Already built', self.setup_game(self.data / 'game-data'))
        self.launch(managed=True, extra={'RECOMPLAUNCHER_MODE': 'bigpicture'})
        settings = self.data / 'user/port-settings.toml'
        self.assertIn('fnr3_fullscreen = true', settings.read_text())
        settings.write_text('fnr3_fullscreen = false\n')
        self.launch(managed=True, extra={'RECOMPLAUNCHER_MODE': 'bigpicture'})
        self.assertIn('false', settings.read_text())
        for row in json.loads(self.state.read_bytes()):
            self.assertIn('--game_data_root=' + str(self.data / 'game-data'), row['args'])
            self.assertIn('--user_data_root=' + str(self.data / 'user'), row['args'])
            self.assertIn('--cache_root=' + str(self.data / 'cache'), row['args'])
            self.assertIn('--log_level=error', row['args'])
            self.assertFalse(row['diagnostics'])
        self.assertEqual(len(list((self.data / 'logs').rglob('attempt.json'))), 2)
        self.assertFalse((self.root / 'local').exists())
        self.assertFalse((self.root / 'xdg').exists())

    def test_repairs_missing_generated_payload_and_missing_original(self):
        (self.data / 'game-data').mkdir(parents=True)
        self.setup_game(self.game)
        icon = self.data / 'cache/input-glyphs/xbox/button.big'
        icon.unlink()
        self.assertIn('progress 1 Ready', self.setup_game())
        self.assertTrue(icon.exists())
        (self.data / 'game-data/gui/menu.big').unlink()
        self.assertIn('wrong-input game', self.setup_game(status=1))
        self.assertFalse(self.ready.exists())
        self.setup_game(self.game)
        self.assertTrue(self.ready.is_file())
        self.assertEqual((self.data / 'game-data/gui/menu.big').read_bytes(), b'menu')

    def test_failure_does_not_replace_retained_data_or_save(self):
        self.setup_game(self.game)
        save = self.data / 'user/keep.sav'
        save.write_text('save')
        (self.game / 'gui/menu.big').write_bytes(b'fail')
        self.assertIn('wrong-input game', self.setup_game(self.game, status=1))
        self.assertFalse(self.ready.exists())
        self.assertEqual((self.data / 'game-data/gui/menu.big').read_bytes(), b'menu')
        self.assertEqual(save.read_text(), 'save')
        self.setup_game()
        self.assertTrue(self.ready.is_file())

    def test_invalid_setup_and_reserved_arguments_never_start_game(self):
        self.launch('--prepare-only', status=1)
        self.launch('--prepare-only', '--game=' + str(self.game), managed=True,
                    extra={'RECOMPLAUNCHER_DATA': 'relative'}, status=1)
        self.launch('--user-data-root', self.user, managed=True, status=1)
        self.launch('--game', self.game, managed=True, status=1)
        self.launch('--game-data-root', self.game, '--iso', self.root / 'nonexistent', status=1)
        self.launch(*self.paths, '--game-data-root', self.game, '--', '--user_data_root=other', status=1)
        self.assertFalse(self.state.exists())
        self.assertFalse(self.ready.exists())

    def test_unsupported_and_supported_iso_paths(self):
        iso = self.root / 'USA copy.iso'
        iso.write_bytes(b'bad')
        self.assertIn('wrong-input game', self.setup_game(iso, 1))
        self.assertFalse((self.data / 'game-data').exists())
        iso.write_bytes(b'iso')
        self.setup_game(iso)
        self.assertTrue(self.ready.is_file())
        self.assertEqual(iso.read_bytes(), b'iso')
        self.launch('--install', '--iso', iso, '--user-data-root', self.user)
        self.launch(*self.paths, '--prepare-only')
        self.assertTrue((self.user / 'game-data/default.xex').is_file())
        self.launch('--install', '--iso', iso, '--user-data-root', self.user, status=1)

    def test_recover_interrupted_swap_and_keep_foreign_data(self):
        self.setup_game(self.game)
        current = self.data / 'game-data'
        current.rename(self.data / '.fnr3-previous')
        self.setup_game()
        self.assertTrue(self.ready.is_file())
        (current / '.fnr3-copy').unlink()
        self.setup_game(self.game, status=1)
        self.assertEqual((current / 'default.xex').read_bytes(), b'xex')

    def test_hard_links_in_selected_data_rejected(self):
        os.link(self.game / 'gui/menu.big', self.root / 'outside')
        self.assertIn('wrong-input game', self.setup_game(self.game, status=1))
        self.assertFalse(self.ready.exists())

    def test_failure_exit_is_propagated(self):
        self.launch(*self.paths, '--game-data-root', self.game, '--', '--log_level=warning',
                    extra={'FNR3_TEST_EXIT': '7', 'FNR3_DIAGNOSTICS_DIR': str(self.root)}, status=7)
        row, = json.loads(self.state.read_bytes())
        self.assertFalse(row['diagnostics'])
        self.assertIn('--log_level=warning', row['args'])
        self.assertNotIn('--log_level=error', row['args'])
