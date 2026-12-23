"""Functions whose address is taken must exist in the generated code. Work: djultra64.

The synthetic cases need no game data. The real one runs where a private build
exists: set FNR3_TEST_SDK to its SDK and FNR3_TEST_GAME_DATA to the game folder.
"""
import contextlib
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import re
import struct
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location('guest_sweep', ROOT / 'tools/port-build/guest_sweep.py')
guest = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(guest)

RDATA, TEXT, DATA, END = 0x82001000, 0x82002000, 0x82003000, 0x82004000
BLR, BCTR, NOP = 0x4E800020, 0x4E800420, 0x60000000
KEY_SOURCE = 'static const uint8_t xe_xex2_retail_key[16] = {' + ', '.join(['0x5A'] * 16) + '};\n'


def branch(source, target, link=0):
    return 0x48000000 | (target - source) & 0x03FFFFFC | link


def beq(source, target):
    return 0x41820000 | (target - source) & 0xFFFC


def load_address(register, value):
    high = (value + 0x8000) >> 16 & 0xFFFF
    return [0x3C000000 | register << 21 | high,
            0x38000000 | register << 21 | register << 16 | value & 0xFFFF]


class Guest:
    """Tiny image plus the generated code for the functions declared in it."""
    def __init__(self):
        self.words, self.functions = {}, {}

    def put(self, address, *words):
        for i, word in enumerate(words):
            self.words[address + 4 * i] = word

    def function(self, address, *words, registered=True):
        self.put(address, *words)
        if registered:
            self.functions[address] = words

    def image(self):
        data = bytearray(END - guest.BASE)
        data[:2] = b'MZ'
        struct.pack_into('<I', data, 0x3C, 0x80)
        struct.pack_into('<4sHH', data, 0x80, b'PE\0\0', 0x1F2, 3)
        struct.pack_into('<H', data, 0x94, 0xE0)
        for i, (name, start) in enumerate(((b'.rdata', RDATA), (b'.text', TEXT), (b'.data', DATA))):
            struct.pack_into('<8sII', data, 0x178 + 40 * i, name, 0x1000, start - guest.BASE)
        for address, word in self.words.items():
            struct.pack_into('>I', data, address - guest.BASE, word)
        return bytes(data)

    def write(self, directory):
        directory.mkdir(parents=True, exist_ok=True)
        init, code = [], []
        for start, words in self.functions.items():
            init.append(f'\t{{ 0x{start:08X}, sub_{start:08X} }},')
            code.append(f'DEFINE_REX_FUNC(sub_{start:08X}) {{')
            for i, word in enumerate(words):
                at = start + 4 * i
                name = {0: 'b', 1: 'bl'}[word & 1] if word >> 26 == 18 else None
                code.append(f'\t// {name} 0x{guest.branch_target(word, at):08x}' if name else '\t// other')
            code.append('}')
        (directory / 'fnr3_init.cpp').write_text('\n'.join(init), encoding='utf-8')
        (directory / 'fnr3_recomp.0.cpp').write_text('\n'.join(code) + '\n', encoding='utf-8')
        return directory


class Sweep(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name)
        self.guest = Guest()
        self.guest.function(TEXT, branch(TEXT, TEXT + 0x40, link=1), BLR)
        self.guest.function(TEXT + 0x40, NOP, BLR)

    def sweep(self):
        image = guest.Image(self.guest.image())
        starts, owners, _ = guest.read_generated(self.guest.write(self.folder / 'generated'), image)
        result = guest.sweep(image, starts, owners)
        return [(row['address'], row['size']) for row in result['missing']], \
            [(row['address'], row['function']) for row in result['interior']]

    def test_registered_functions_pass(self):
        self.guest.put(DATA, TEXT, TEXT + 0x40)
        self.assertEqual(self.sweep(), ([], []))

    def test_function_hidden_behind_bctr_is_reported_from_a_table(self):
        self.guest.function(TEXT + 0x100, NOP, BCTR)
        self.guest.function(TEXT + 0x108, NOP, NOP, BCTR, registered=False)
        self.guest.function(TEXT + 0x114, NOP, branch(TEXT + 0x118, TEXT), registered=False)
        for section in (RDATA, DATA):
            with self.subTest(section=hex(section)):
                self.guest.put(section, TEXT + 0x100, TEXT + 0x108, TEXT + 0x114)
                self.assertEqual(self.sweep(), ([(TEXT + 0x108, 12), (TEXT + 0x114, 8)], []))

    def test_address_built_with_immediates_is_reported(self):
        # The low half is negative for one of them, so both carries are covered.
        hidden = TEXT + 0x200
        self.guest.function(hidden, NOP, BLR, registered=False)
        self.guest.function(TEXT + 0x80, *load_address(11, hidden), BLR)
        self.assertEqual(self.sweep()[0], [(hidden, 8)])

    def test_overwritten_register_builds_no_address(self):
        upper, lower = load_address(11, TEXT + 0x200)
        self.guest.put(TEXT + 0x200, NOP, BLR)
        self.guest.function(TEXT + 0x80, upper, 0x81630000, lower, BLR)  # lwz r11,0(r3)
        self.assertEqual(self.sweep(), ([], []))

    def test_branch_over_an_exit_belongs_to_the_same_body(self):
        start = TEXT + 0x200
        self.guest.put(start, beq(start, start + 12), NOP, BCTR, NOP, BLR, NOP)
        self.guest.put(DATA, start)
        self.assertEqual(self.sweep()[0], [(start, 20)])

    def test_reference_into_another_function_is_reported(self):
        self.guest.put(DATA, TEXT + 0x44)
        self.assertEqual(self.sweep(), ([], [(TEXT + 0x44, TEXT + 0x40)]))

    def test_switch_table_and_local_label_pass_only_for_their_function(self):
        start, table = TEXT + 0x80, TEXT + 0xA0
        self.guest.function(start, *load_address(12, table), *load_address(10, start + 0x14), BCTR, NOP, BLR)
        self.guest.put(table, start + 0x14, start + 0x18, start + 0x14)
        self.assertEqual(self.sweep(), ([], []))
        self.guest.put(DATA, table)
        self.assertEqual(len(self.sweep()[0]), 1)

    def test_exception_scope_table_is_not_a_call(self):
        self.guest.put(TEXT + 0x300, TEXT + 0x40, RDATA)
        self.guest.put(TEXT + 0x320, NOP, BLR)
        self.guest.put(RDATA, 1, TEXT + 0x40, TEXT + 0x44, 1, TEXT + 0x320)
        self.assertEqual(self.sweep(), ([], []))
        self.guest.put(RDATA + 0x20, TEXT + 0x320)
        self.assertEqual(self.sweep()[0], [(TEXT + 0x320, 8)])

    def test_code_from_another_image_is_rejected(self):
        image = guest.Image(self.guest.image())
        self.guest.functions[TEXT] = (branch(TEXT, TEXT + 0x48, link=1), BLR)
        with self.assertRaisesRegex(ValueError, 'differs from the image'):
            guest.read_generated(self.guest.write(self.folder / 'generated'), image)

    def test_missing_generated_code_is_an_error_not_a_pass(self):
        (self.folder / 'empty').mkdir()
        (self.folder / 'empty/fnr3_init.cpp').write_text('')
        with self.assertRaisesRegex(ValueError, 'No generated code'):
            guest.read_generated(self.folder / 'empty', guest.Image(self.guest.image()))

    def executable(self, body, blocks, encryption=0, security_key=bytes(16)):
        header, security, info = 0x400, 0x100, 0x300
        data = bytearray(header)
        struct.pack_into('>4s5I', data, 0, b'XEX2', 1, header, 0, security, 2)
        struct.pack_into('>IIII', data, 24, 0x3FF, info, 0x10201, guest.BASE)
        data[security + 0x150:security + 0x160] = security_key
        struct.pack_into('>IHH', data, info, 8 + 8 * len(blocks), encryption, 1)
        for i, block in enumerate(blocks):
            struct.pack_into('>II', data, info + 8 + 8 * i, *block)
        path = self.folder / 'default.xex'
        path.write_bytes(bytes(data) + body)
        return path

    def test_check_reads_an_executable_and_fails_on_a_hidden_function(self):
        sdk = self.folder / 'sdk'
        (sdk / 'src/system').mkdir(parents=True)
        (sdk / 'src/system/xex_module.cpp').write_text(KEY_SOURCE)
        for hidden in (False, True):
            if hidden:
                self.guest.put(DATA, TEXT + 0x200)
                self.guest.put(TEXT + 0x200, NOP, BLR)
            image = self.guest.image()
            generated = self.guest.write(self.folder / 'generated')
            split = DATA - guest.BASE + 0x100
            xex = self.executable(image[:split], [(split, len(image) - split)])
            self.assertEqual(guest.load_image(xex, bytes(16)), image)
            with contextlib.redirect_stdout(io.StringIO()) as output:
                self.assertEqual(guest.check(xex, sdk, generated), not hidden)
            self.assertEqual('UNREGISTERED 0x82002200, 8 bytes: .data@82003000' in output.getvalue(), hidden)
            with self.assertRaisesRegex(ValueError, 'supported edition'):
                guest.check(xex, sdk, generated, digest='0' * 64)

    def test_decryption_matches_the_published_vectors(self):
        # NIST SP 800-38A F.2.2. The vector's IV is applied by hand because this
        # format always starts from zero.
        key = bytes.fromhex('2b7e151628aed2a6abf7158809cf4f3c')
        cipher = bytes.fromhex('7649abac8119b246cee98e9b12e9197d5086cb9b507219ee95db113a917678b2'
                               '73bed6b8e3c1743b7116e69e222295163ff1caa1681fac09120eca307586e1a7')
        plain = bytes.fromhex('6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51'
                              '30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710')
        result = bytearray(guest.aes_cbc_decrypt(key, cipher))
        for i in range(16):
            result[i] ^= i
        self.assertEqual(bytes(result), plain)


def hand_added(text):
    return {int(address, 16): int(size, 16) for address, size in re.findall(
        r'^(0x[0-9A-F]{8}) = \{ size = (0x[0-9A-F]+) \}', text, re.M)}


class HandAddedFunctions(unittest.TestCase):
    """Runs everywhere. Without the game nobody else would notice a lost entry."""
    COUNT, DIGEST = 106, '51f5cb5f75b3d856501b8623e15850c37235817296443b01e8e6c35e91c7b6f2'

    def digest(self, listed):
        return hashlib.sha256('\n'.join(f'{a:08X} {size:X}' for a, size in sorted(listed.items())).encode()).hexdigest()

    def test_every_entry_is_still_registered(self):
        text = (ROOT / 'fnr3_analysis.toml').read_text(encoding='utf-8')
        listed = hand_added(text)
        self.assertEqual((len(listed), self.digest(listed)), (self.COUNT, self.DIGEST),
                         'fnr3_analysis.toml changed: run RealGame with the game data, then update COUNT and DIGEST')
        # The simple reader above must see every active line of the table.
        table = re.search(r'^\[functions\]$(.*?)(?=^\[|\Z)', text, re.M | re.S)[1]
        self.assertEqual(sum(bool(line.strip()) and not line.lstrip().startswith('#') for line in table.splitlines()), self.COUNT)

    def test_a_removed_entry_or_another_size_is_noticed(self):
        listed = hand_added((ROOT / 'fnr3_analysis.toml').read_text(encoding='utf-8'))
        for change in ({0x8268A178: None}, {0x824DCA38: None}, {0x8268A178: 0x1C}):
            other = {a: size for a, size in {**listed, **change}.items() if size is not None}
            self.assertNotEqual(self.digest(other), self.DIGEST)


class RealGame(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sdk, data = os.environ.get('FNR3_TEST_SDK'), os.environ.get('FNR3_TEST_GAME_DATA')
        if not sdk or not data:
            raise unittest.SkipTest('set FNR3_TEST_SDK and FNR3_TEST_GAME_DATA')
        cls.sdk, cls.xex = Path(sdk), Path(data) / 'default.xex'
        cls.generated = cls.sdk.parent / 'project/generated/default'
        if not (cls.generated / 'fnr3_init.cpp').is_file() or not cls.xex.is_file():
            raise unittest.SkipTest('needs a private build with its generated code')

    def test_every_address_taken_has_its_function(self):
        digest = json.loads((ROOT / 'config/input-manifest.json').read_text())['xex']['sha256']
        with contextlib.redirect_stdout(io.StringIO()) as output:
            passed = guest.check(self.xex, self.sdk, self.generated, digest)
        self.assertTrue(passed, output.getvalue())

    def test_every_hand_added_function_would_be_found_again(self):
        listed = hand_added((ROOT / 'fnr3_analysis.toml').read_text(encoding='utf-8'))
        image = guest.Image(guest.load_image(self.xex, guest.retail_key(self.sdk)))
        starts, owners, _ = guest.read_generated(self.generated, image)
        starts = {address: name for address, name in starts.items() if address not in listed}
        owners = {address: kept for address, names in owners.items() if (kept := names - listed.keys())}
        result = guest.sweep(image, starts, owners)
        self.assertEqual({row['address']: row['size'] for row in result['missing']}, listed)


if __name__ == '__main__':
    unittest.main()
