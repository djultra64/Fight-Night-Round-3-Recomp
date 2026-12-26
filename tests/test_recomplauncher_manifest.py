"""Player-facing launcher metadata must agree with the native settings. Work: djultra64."""
import json
from pathlib import Path
import re
import tomllib
import unittest

ROOT = Path(__file__).resolve().parents[1]


class LauncherProfile(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.profile = json.loads((ROOT / 'recomplauncher.json').read_text(encoding='utf-8'))

    def test_supported_copy_and_preparation(self):
        profile = self.profile
        self.assertEqual(list(profile)[0], '$schema')
        self.assertEqual(profile['repo'], 'djultra64/Fight-Night-Round-3-Recomp')
        record = json.loads((ROOT / 'config/input-manifest.json').read_text())
        game, = profile['inputs']
        self.assertEqual((game['role'], game['id']), ('game', 'game'))
        self.assertEqual(game['check']['ids'], [record['title_id']])
        self.assertEqual(game['formats'], [{'type': 'file', 'extensions': ['iso']}, {'type': 'folder'}])
        dump, = game['dumps']
        self.assertEqual(dump['size'], record['iso']['size'])
        docs = (ROOT / 'docs/beta/installation.md').read_text(encoding='utf-8')
        self.assertIn(f"CRC32 `{dump['crc32']}`", docs)
        self.assertEqual(profile['start'].get('opens'), 'game')
        self.assertEqual(profile['start'].get('args', []), [])
        prepare = profile['prepare']
        self.assertEqual(prepare['program'], profile['start']['program'])
        self.assertTrue(prepare['keeps_copy'])
        self.assertEqual(prepare['args'], ['--prepare-only', '--game={input:game}'])
        self.assertEqual(set(prepare['done']), {
            '{data}/.fnr3-ready', '{data}/game-data/default.xex',
            '{data}/cache/port-overrides/manifest.json', '{data}/cache/input-glyphs/manifest.json',
        })

    def test_backups_exclude_game_cache_and_logs(self):
        profile = self.profile
        self.assertEqual(profile['saves'], ['{data}/user'])
        self.assertEqual(profile['config'][0]['file'], [{'path': '{data}/user/port-settings.toml'}])
        self.assertEqual(profile['folders']['game'], [{'path': '{data}/game-data'}])
        self.assertEqual(profile['folders']['logs'], [{'path': '{data}/logs'}])
        for action in profile['actions']:
            self.assertIn(action['open'], profile['folders'])
        for places in profile['folders'].values():
            for place in places:
                self.assertTrue(place['path'].startswith('{data}/'))
                self.assertNotIn('..', place['path'])

    def test_choices_round_trip_as_native_toml(self):
        declarations = '\n'.join((ROOT / 'src' / name).read_text(encoding='utf-8')
                                 for name in ('port_graphics.cpp', 'port_input.cpp'))
        # Accepted from older settings files, only to be replaced.
        header = (ROOT / 'src/port_graphics.h').read_text(encoding='utf-8')
        retired = set(re.findall(r'\{"([^"]+)"', header.split('kRetiredResolutions{{')[1].split('}};')[0]))
        self.assertEqual(retired, {'900p', '1800p'})
        options = self.profile['settings']
        seen = set()
        for setting in options:
            self.assertEqual(setting['in'], self.profile['config'][0]['id'])
            default, = setting['defaults'].items()
            key, literal = default
            self.assertNotIn(key, seen)
            seen.add(key)
            decl = re.search(r'REXCVAR_DEFINE_(STRING|BOOL)\(\s*' + re.escape(key) +
                             r'\s*,\s*("[^"]+"|true|false),([^;]+);', declarations)
            self.assertIsNotNone(decl, key)
            self.assertEqual(literal, decl[2])
            expected = ({False, True} if decl[1] == 'BOOL' else
                        set(re.findall(r'"([^"]+)"', decl[3].split('.allowed(')[1])))
            if key == 'fnr3_resolution':
                self.assertLess(retired, expected)
                expected -= retired
            values = []
            for choice in setting['choices']:
                self.assertEqual(list(choice['set']), [key])
                toml = f"{key} = {choice['set'][key]}\n"
                values.append(tomllib.loads(toml)[key])
            self.assertCountEqual(expected, values)
        self.assertEqual(seen, {'fnr3_resolution', 'fnr3_fullscreen', 'fnr3_frame_rate', 'fnr3_fxaa',
                                'fnr3_texture_filter', 'fnr3_input_family'})
